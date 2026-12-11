// Protoc plugin that writes the benchmark's glue between stock protobuf and
// wolaz, for the fleetbench messages.
//
// For each input `foo.proto` it writes `foo.bench.hpp`, which declares, in
// namespace wolaz_bench, for every message M:
//
//   // Encodes every field set in the stock message `in` with the wolaz
//   // encoder `out`, in field-number order, as stock protobuf does.
//   void Fill(encode::M& out, const M& in);
//
//   // Decodes every field of the wolaz-decoded `m`, and every submessage,
//   // recursively, passing each value to benchmark::DoNotOptimize. False if
//   // any submessage fails to decode.
//   bool Walk(const decode::M& m);
//
// Fill gives the wolaz encoder the same input data that stock protobuf's
// encoder reads. Walk makes wolaz's lazy decoder do at least the work that
// stock protobuf's eager parser does.
//
// The naming rules are wolaz's (see plugin/main.cpp) for the simple case the
// fleetbench messages are: field names that are already distinct C++
// identifiers, and no oneofs, maps, groups or extensions. Anything else is
// reported as an error rather than guessed at.

#include <algorithm>
#include <cctype>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "absl/strings/str_cat.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/string_view.h"
#include "google/protobuf/compiler/code_generator.h"
#include "google/protobuf/compiler/plugin.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/io/zero_copy_stream.h"

namespace {

using google::protobuf::Descriptor;
using google::protobuf::EnumDescriptor;
using google::protobuf::FieldDescriptor;
using google::protobuf::FileDescriptor;
using google::protobuf::compiler::CodeGenerator;
using google::protobuf::compiler::GeneratorContext;

// `Outer.Inner` is `Outer_Inner` in both wolaz's and stock protobuf's
// generated code.
template <class D>
std::string FlatName(const D* d) {
  std::string name(d->name());
  for (const Descriptor* p = d->containing_type(); p != nullptr;
       p = p->containing_type()) {
    name = absl::StrCat(p->name(), "_", name);
  }
  return name;
}

std::string Namespace(const FileDescriptor* f) {
  return absl::StrCat("::", absl::StrReplaceAll(f->package(), {{".", "::"}}));
}

std::string Stock(const Descriptor* d) {
  return absl::StrCat(Namespace(d->file()), "::", FlatName(d));
}
std::string Decode(const Descriptor* d) {
  return absl::StrCat(Namespace(d->file()), "::decode::", FlatName(d));
}
std::string Encode(const Descriptor* d) {
  return absl::StrCat(Namespace(d->file()), "::encode::", FlatName(d));
}
std::string DecodeEnum(const EnumDescriptor* e) {
  return absl::StrCat(Namespace(e->file()), "::decode::", FlatName(e));
}

void CollectMessages(const Descriptor* d, std::vector<const Descriptor*>* out) {
  out->push_back(d);
  for (int i = 0; i < d->nested_type_count(); ++i) {
    CollectMessages(d->nested_type(i), out);
  }
}

std::vector<const FieldDescriptor*> FieldsInNumberOrder(const Descriptor* d) {
  std::vector<const FieldDescriptor*> fields;
  for (int i = 0; i < d->field_count(); ++i) fields.push_back(d->field(i));
  std::sort(fields.begin(), fields.end(),
            [](const FieldDescriptor* a, const FieldDescriptor* b) {
              return a->number() < b->number();
            });
  return fields;
}

bool IsIdentifier(absl::string_view s) {
  if (s.empty() || std::isdigit(static_cast<unsigned char>(s[0]))) {
    return false;
  }
  for (const char c : s) {
    if (!std::islower(static_cast<unsigned char>(c)) &&
        !std::isdigit(static_cast<unsigned char>(c)) && c != '_') {
      return false;
    }
  }
  return s.find("__") == absl::string_view::npos;
}

// Empty if the generator handles `d`, else the reason it does not.
std::string Unsupported(const Descriptor* d) {
  if (d->real_oneof_decl_count() != 0) return "oneofs";
  if (d->extension_range_count() != 0) return "extensions";
  // Stock protobuf's accessors are the lowercased field name, and wolaz's
  // are the field name with keywords and clashes suffixed. Lowercase names
  // that cannot clash are the same in both.
  std::set<std::string> names;
  for (int i = 0; i < d->field_count(); ++i) {
    const FieldDescriptor* f = d->field(i);
    if (f->is_map()) return "maps";
    if (f->type() == FieldDescriptor::TYPE_GROUP) return "groups";
    const std::string name(f->name());
    if (!IsIdentifier(name) || name == FlatName(d) || name == "out_" ||
        name == "ctx_" || name == "encoder_context") {
      return absl::StrCat("field name ", name);
    }
    names.insert(name);
  }
  for (const std::string& name : names) {
    if (names.count(absl::StrCat(name, "_add")) != 0) {
      return absl::StrCat("field names ", name, " and ", name, "_add");
    }
  }
  return "";
}

void WriteFill(const Descriptor* d, std::string* o) {
  absl::StrAppend(o, "inline void Fill(", Encode(d), "& out, const ", Stock(d),
                  "& in) {\n");
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    const std::string n(f->name());
    const bool message = f->type() == FieldDescriptor::TYPE_MESSAGE;
    const bool text = f->type() == FieldDescriptor::TYPE_STRING ||
                      f->type() == FieldDescriptor::TYPE_BYTES;
    const bool enumeration = f->type() == FieldDescriptor::TYPE_ENUM;
    if (f->is_repeated() && message) {
      absl::StrAppend(o, "  for (const auto& v : in.", n, "()) {\n",
                      "    out.", n, "_add([&v](", Encode(f->message_type()),
                      "& sub) { Fill(sub, v); });\n", "  }\n");
    } else if (f->is_repeated() && text) {
      absl::StrAppend(o, "  for (const auto& v : in.", n, "()) {\n",
                      "    out.", n, "_add(View(v));\n", "  }\n");
    } else if (f->is_repeated() && enumeration) {
      // Stock protobuf holds repeated enums as int.
      const std::string e = DecodeEnum(f->enum_type());
      absl::StrAppend(
          o, "  out.", n, "(::wolaz::filter_transform(in.", n,
          "(), [](const int& v) { return ::wolaz::optional<", e,
          ">{static_cast<", e, ">(v)}; }));\n");
    } else if (f->is_repeated()) {
      absl::StrAppend(o, "  out.", n, "(in.", n, "());\n");
    } else {
      std::string value = absl::StrCat("in.", n, "()");
      if (message) {
        value = absl::StrCat("[&in](", Encode(f->message_type()),
                             "& sub) { Fill(sub, in.", n, "()); }");
      } else if (text) {
        value = absl::StrCat("View(in.", n, "())");
      } else if (enumeration) {
        value = absl::StrCat("static_cast<", DecodeEnum(f->enum_type()),
                             ">(static_cast<int>(in.", n, "()))");
      }
      if (f->has_presence()) {
        absl::StrAppend(o, "  if (in.has_", n, "()) {\n", "    out.", n, "(",
                        value, ");\n", "  }\n");
      } else {
        absl::StrAppend(o, "  out.", n, "(", value, ");\n");
      }
    }
  }
  absl::StrAppend(o, "}\n\n");
}

void WriteWalk(const Descriptor* d, std::string* o) {
  absl::StrAppend(o, "inline bool Walk(const ", Decode(d), "& m) {\n");
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    const std::string n(f->name());
    if (f->type() == FieldDescriptor::TYPE_MESSAGE) {
      const std::string walk =
          "const auto sub = $.get();\n"
          "    if (!sub.has_value() || !Walk(*sub)) {\n"
          "      return false;\n"
          "    }\n";
      if (f->is_repeated()) {
        absl::StrAppend(o, "  for (const auto& v : m.", n, ") {\n    ",
                        absl::StrReplaceAll(walk, {{"$", "v"}}), "  }\n");
      } else {
        absl::StrAppend(o, "  if (m.", n, ".has_value()) {\n    ",
                        absl::StrReplaceAll(walk, {{"$", "m." + n}}), "  }\n");
      }
    } else if (f->is_repeated()) {
      absl::StrAppend(o, "  for (const auto v : m.", n, ") {\n",
                      "    Receive(v);\n", "  }\n");
    } else {
      absl::StrAppend(o, "  if (m.", n, ".has_value()) {\n", "    Receive(*m.",
                      n, ");\n", "  }\n");
    }
  }
  absl::StrAppend(o, "  return true;\n}\n\n");
}

std::string BaseName(const FileDescriptor* f) {
  std::string base(f->name());
  const absl::string_view suffix = ".proto";
  if (absl::EndsWith(base, suffix)) base.resize(base.size() - suffix.size());
  return base;
}

class BenchGenerator : public CodeGenerator {
 public:
  bool Generate(const FileDescriptor* file, const std::string& /*parameter*/,
                GeneratorContext* context, std::string* error) const override {
    if (file->dependency_count() != 0) {
      *error = absl::StrCat(file->name(), ": imports are not supported");
      return false;
    }
    std::vector<const Descriptor*> messages;
    for (int i = 0; i < file->message_type_count(); ++i) {
      CollectMessages(file->message_type(i), &messages);
    }
    for (const Descriptor* d : messages) {
      const std::string why = Unsupported(d);
      if (!why.empty()) {
        *error = absl::StrCat(d->full_name(), ": not supported: ", why);
        return false;
      }
    }

    const std::string base = BaseName(file);
    std::string guard = absl::StrCat("WOLAZ_BENCH_", base, "_HPP");
    for (char& c : guard) {
      c = std::isalnum(static_cast<unsigned char>(c))
              ? static_cast<char>(std::toupper(static_cast<unsigned char>(c)))
              : '_';
    }
    std::string o = absl::StrCat(
        "// Generated by protoc-gen-wolaz-bench. DO NOT EDIT.\n"
        "// source: ", file->name(), "\n\n",
        "#ifndef ", guard, "\n#define ", guard, "\n\n",
        "#include \"benchmark/bench_support.hpp\"\n",
        "#include \"", base, ".pb.h\"\n",
        "#include \"", base, ".wolaz.hpp\"\n\n",
        "namespace wolaz_bench {\n\n");
    for (const Descriptor* d : messages) {
      absl::StrAppend(&o, "void Fill(", Encode(d), "& out, const ", Stock(d),
                      "& in);\n", "bool Walk(const ", Decode(d), "& m);\n");
    }
    absl::StrAppend(&o, "\n");
    for (const Descriptor* d : messages) {
      WriteFill(d, &o);
      WriteWalk(d, &o);
    }
    absl::StrAppend(&o, "}  // namespace wolaz_bench\n\n#endif  // ", guard,
                    "\n");

    std::unique_ptr<google::protobuf::io::ZeroCopyOutputStream> out(
        context->Open(absl::StrCat(base, ".bench.hpp")));
    void* data = nullptr;
    int size = 0;
    std::size_t written = 0;
    while (written < o.size()) {
      if (!out->Next(&data, &size)) {
        *error = "failed writing generated header";
        return false;
      }
      const std::size_t n =
          std::min(o.size() - written, static_cast<std::size_t>(size));
      std::copy_n(o.data() + written, n, static_cast<char*>(data));
      written += n;
      if (n < static_cast<std::size_t>(size)) {
        out->BackUp(size - static_cast<int>(n));
      }
    }
    return true;
  }
};

}  // namespace

int main(int argc, char* argv[]) {
  BenchGenerator generator;
  return google::protobuf::compiler::PluginMain(argc, argv, &generator);
}
