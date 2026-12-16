// Protoc plugin for Wolaz protobuf.
//
// This plugin is written in terms of the Google stock C++ protoc plugin, but
// the code it generates is written in terms of the runtime/wolaz library.
//
// For each input `foo.proto` it writes `foo.wolaz.hpp`.

#include <algorithm>
#include <cstdint>
#include <cctype>
#include <map>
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
#include "google/protobuf/io/printer.h"
#include "google/protobuf/io/zero_copy_stream.h"

namespace {

using google::protobuf::Descriptor;
using google::protobuf::EnumDescriptor;
using google::protobuf::FieldDescriptor;
using google::protobuf::FileDescriptor;
using google::protobuf::OneofDescriptor;
using google::protobuf::compiler::CodeGenerator;
using google::protobuf::compiler::GeneratorContext;
using google::protobuf::io::Printer;

// ---------------------------------------------------------------------------
// Naming
// ---------------------------------------------------------------------------

// C++ keywords, which are legal identifiers in .proto.
//
// Descriptor accessors return absl::string_view in protobuf >= 22, so the
// naming helpers take string_view and materialise std::string only where one
// is actually needed.
bool IsCppKeyword(absl::string_view s) {
  static const std::set<std::string>* kKeywords = new std::set<std::string>{
      "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand",
      "bitor", "bool", "break", "case", "catch", "char", "char16_t",
      "char32_t", "char8_t", "class", "co_await", "co_return", "co_yield",
      "compl", "concept", "const", "const_cast", "consteval", "constexpr",
      "constinit", "continue", "decltype", "default", "delete", "do",
      "double", "dynamic_cast", "else", "enum", "explicit", "export",
      "extern", "false", "float", "for", "friend", "goto", "if", "inline",
      "int", "long", "mutable", "namespace", "new", "noexcept", "not",
      "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected",
      "public", "register", "reinterpret_cast", "requires", "return",
      "short", "signed", "sizeof", "static", "static_assert", "static_cast",
      "struct", "switch", "template", "this", "thread_local", "throw",
      "true", "try", "typedef", "typeid", "typename", "union", "unsigned",
      "using", "virtual", "void", "volatile", "wchar_t", "while", "xor",
      "xor_eq",
  };
  return kKeywords->count(std::string(s)) != 0;
}

// A valid, unreserved C++ identifier for the proto identifier `name`.
//
// C++ reserves identifiers that begin with an underscore or contain two in a
// row (AUTOSAR A17-0-1), and proto allows both, so leading underscores are
// dropped and runs of underscores collapsed to one. A keyword gets a trailing
// underscore.
std::string CppIdentifier(absl::string_view name) {
  std::string out;
  for (const char c : name) {
    if (c != '_' || (!out.empty() && out.back() != '_')) out += c;
  }
  if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) {
    out.insert(0, "x");
  }
  if (IsCppKeyword(out)) out += "_";
  return out;
}

// The names already taken in one C++ scope.
class Scope {
 public:
  // Takes `name`, or if it is taken, `name` with the first free numeric
  // suffix.
  std::string Claim(const std::string& name) {
    std::string candidate = name;
    for (int i = 1; used_.count(candidate) != 0; ++i) {
      candidate = absl::StrCat(name, i);
    }
    used_.insert(candidate);
    return candidate;
  }

  // Assigns C++ names to a list of distinct proto names, in order. A proto
  // name that is already a usable C++ identifier keeps it; only names that
  // had to change can pick up a suffix.
  std::vector<std::string> ClaimAll(const std::vector<std::string>& names) {
    std::vector<std::string> out(names.size());
    for (size_t i = 0; i < names.size(); ++i) {
      if (CppIdentifier(names[i]) == names[i]) out[i] = Claim(names[i]);
    }
    for (size_t i = 0; i < names.size(); ++i) {
      if (out[i].empty()) out[i] = Claim(CppIdentifier(names[i]));
    }
    return out;
  }

 private:
  std::set<std::string> used_;
};

// The C++ names of a message's fields and oneofs, which share the scope of
// the generated struct. Each oneof has an enum type named after it and a
// `<oneof>_case` member.
struct MessageNames {
  std::map<const FieldDescriptor*, std::string> field;
  std::map<const OneofDescriptor*, std::string> oneof;
  std::map<const OneofDescriptor*, std::string> oneof_case;
  // The enumerator of each oneof's enum that means "no member set".
  std::map<const OneofDescriptor*, std::string> not_set;
};

MessageNames NamesOf(const Descriptor* d) {
  std::vector<std::string> proto;
  for (int i = 0; i < d->field_count(); ++i) {
    proto.emplace_back(d->field(i)->name());
  }
  for (int i = 0; i < d->real_oneof_decl_count(); ++i) {
    proto.emplace_back(d->oneof_decl(i)->name());
  }
  Scope scope;
  const std::vector<std::string> cpp = scope.ClaimAll(proto);

  MessageNames names;
  for (int i = 0; i < d->field_count(); ++i) {
    names.field[d->field(i)] = cpp[static_cast<size_t>(i)];
  }
  for (int i = 0; i < d->real_oneof_decl_count(); ++i) {
    const OneofDescriptor* oneof = d->oneof_decl(i);
    const std::string& name = cpp[static_cast<size_t>(d->field_count() + i)];
    names.oneof[oneof] = name;
    names.oneof_case[oneof] = scope.Claim(absl::StrCat(name, "_case"));

    // The oneof's enumerators: its members, and NOT_SET unless a member has
    // that name already.
    Scope enumerators;
    for (int j = 0; j < oneof->field_count(); ++j) {
      enumerators.Claim(names.field[oneof->field(j)]);
    }
    names.not_set[oneof] = enumerators.Claim("NOT_SET");
  }
  return names;
}

// The C++ names of an enum's values, in declaration order.
std::vector<std::string> ValueNamesOf(const EnumDescriptor* e) {
  std::vector<std::string> proto;
  for (int i = 0; i < e->value_count(); ++i) {
    proto.emplace_back(e->value(i)->name());
  }
  return Scope().ClaimAll(proto);
}

// Nested types are flattened into the enclosing namespace with `_` joins, so
// that `Outer.Inner` becomes `Outer_Inner`. Flattening (rather than real C++
// nesting) keeps every generated struct forward-declarable, which recursive
// definitions require.
std::string FlatName(const Descriptor* d) {
  std::string name(d->name());
  for (const Descriptor* p = d->containing_type(); p != nullptr;
       p = p->containing_type()) {
    name = absl::StrCat(p->name(), "_", name);
  }
  return name;
}

std::string FlatName(const EnumDescriptor* d) {
  std::string name(d->name());
  for (const Descriptor* p = d->containing_type(); p != nullptr;
       p = p->containing_type()) {
    name = absl::StrCat(p->name(), "_", name);
  }
  return name;
}

// The C++ namespace corresponding to a proto package.
std::string NamespaceOf(const FileDescriptor* f) {
  if (f->package().empty()) return "";
  return absl::StrReplaceAll(f->package(), {{".", "::"}});
}

std::vector<std::string> NamespaceParts(const FileDescriptor* f) {
  std::vector<std::string> parts;
  std::string cur;
  for (char c : f->package()) {
    if (c == '.') {
      if (!cur.empty()) parts.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) parts.push_back(cur);
  return parts;
}

// Fully qualified name of a generated type, as referenced from any scope.
std::string QualifiedDecode(const Descriptor* d) {
  const std::string ns = NamespaceOf(d->file());
  return ns.empty() ? absl::StrCat("::decode::", FlatName(d))
                    : absl::StrCat("::", ns, "::decode::", FlatName(d));
}
std::string QualifiedEnum(const EnumDescriptor* d) {
  const std::string ns = NamespaceOf(d->file());
  return ns.empty() ? absl::StrCat("::decode::", FlatName(d))
                    : absl::StrCat("::", ns, "::decode::", FlatName(d));
}

// `text`, a comment from a .proto file, as C++ line comments: each line
// prefixed with `prefix` and "// ". protoc gives a `//` comment's lines with
// their leading space, and a `/* */` comment's lines without, so the space
// is added only where it is missing.
std::string CommentLines(absl::string_view text, absl::string_view prefix) {
  std::string out;
  while (!text.empty() && text.back() == '\n') text.remove_suffix(1);
  while (!text.empty()) {
    const size_t end = text.find('\n');
    absl::string_view line = text.substr(0, end);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) {
      line.remove_suffix(1);
    }
    const absl::string_view space =
        (line.empty() || line.front() == ' ') ? "" : " ";
    absl::StrAppend(&out, prefix, "//", space, line, "\n");
    text = (end == absl::string_view::npos) ? absl::string_view()
                                            : text.substr(end + 1);
  }
  return out;
}

// `heading`, then the comments written with `d` in the .proto file, if
// protoc was given them, as C++ line comments indented by `prefix`.
template <class D>
std::string SourceComment(const D* d, absl::string_view heading,
                          absl::string_view prefix) {
  std::string out = absl::StrCat(prefix, "// ", heading, "\n");
  google::protobuf::SourceLocation location;
  if (d->GetSourceLocation(&location)) {
    const std::string comments =
        CommentLines(location.leading_comments, prefix) +
        CommentLines(location.trailing_comments, prefix);
    if (!comments.empty()) absl::StrAppend(&out, prefix, "//\n", comments);
  }
  return out;
}

// The comment for a message's generated struct or class: the message's full
// name, then its comments from the .proto file.
std::string MessageComment(const Descriptor* d) {
  return SourceComment(d, d->full_name(), "");
}

std::string IncludeGuard(const FileDescriptor* f) {
  std::string g = absl::StrCat("WOLAZ_GENERATED_", f->name());
  for (char& c : g) {
    if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return g;
}

std::string HeaderName(const FileDescriptor* f) {
  std::string base(f->name());
  const std::string suffix = ".proto";
  if (base.size() > suffix.size() &&
      base.compare(base.size() - suffix.size(), suffix.size(), suffix) == 0) {
    base = base.substr(0, base.size() - suffix.size());
  }
  return absl::StrCat(base, ".wolaz.hpp");
}

// ---------------------------------------------------------------------------
// Type mapping
// ---------------------------------------------------------------------------

// Whether a `string` field must be valid UTF-8. proto3 requires it; proto2
// does not, and decodes an unchecked string like `bytes`; editions decide with
// `features.utf8_validation`. The descriptor resolves all three.
bool ValidatesUtf8(const FieldDescriptor* f) {
  return f->requires_utf8_validation();
}

// The wolaz codec that decodes this field's type.
std::string CodecOf(const FieldDescriptor* f) {
  switch (f->type()) {
    case FieldDescriptor::TYPE_DOUBLE:   return "::wolaz::codec::double_";
    case FieldDescriptor::TYPE_FLOAT:    return "::wolaz::codec::float_";
    case FieldDescriptor::TYPE_INT64:    return "::wolaz::codec::int64_";
    case FieldDescriptor::TYPE_UINT64:   return "::wolaz::codec::uint64_";
    case FieldDescriptor::TYPE_INT32:    return "::wolaz::codec::int32_";
    case FieldDescriptor::TYPE_FIXED64:  return "::wolaz::codec::fixed64_";
    case FieldDescriptor::TYPE_FIXED32:  return "::wolaz::codec::fixed32_";
    case FieldDescriptor::TYPE_BOOL:     return "::wolaz::codec::bool_";
    case FieldDescriptor::TYPE_STRING:
      return ValidatesUtf8(f) ? "::wolaz::codec::string_"
                              : "::wolaz::codec::bytes_";
    case FieldDescriptor::TYPE_BYTES:    return "::wolaz::codec::bytes_";
    case FieldDescriptor::TYPE_UINT32:   return "::wolaz::codec::uint32_";
    case FieldDescriptor::TYPE_SFIXED32: return "::wolaz::codec::sfixed32_";
    case FieldDescriptor::TYPE_SFIXED64: return "::wolaz::codec::sfixed64_";
    case FieldDescriptor::TYPE_SINT32:   return "::wolaz::codec::sint32_";
    case FieldDescriptor::TYPE_SINT64:   return "::wolaz::codec::sint64_";
    case FieldDescriptor::TYPE_ENUM:
      return absl::StrCat("::wolaz::codec::enum_<", QualifiedEnum(f->enum_type()),
                          ">");
    case FieldDescriptor::TYPE_MESSAGE:
      return absl::StrCat("::wolaz::codec::message_<",
                          QualifiedDecode(f->message_type()), ">");
    case FieldDescriptor::TYPE_GROUP:
      return absl::StrCat("::wolaz::codec::group_<",
                          QualifiedDecode(f->message_type()), ">");
  }
  return "";
}

// The C++ type a singular field of this type decodes to.
std::string DecodeValueType(const FieldDescriptor* f) {
  switch (f->type()) {
    case FieldDescriptor::TYPE_DOUBLE:   return "double";
    case FieldDescriptor::TYPE_FLOAT:    return "float";
    case FieldDescriptor::TYPE_INT64:
    case FieldDescriptor::TYPE_SFIXED64:
    case FieldDescriptor::TYPE_SINT64:   return "std::int64_t";
    case FieldDescriptor::TYPE_UINT64:
    case FieldDescriptor::TYPE_FIXED64:  return "std::uint64_t";
    case FieldDescriptor::TYPE_INT32:
    case FieldDescriptor::TYPE_SFIXED32:
    case FieldDescriptor::TYPE_SINT32:   return "std::int32_t";
    case FieldDescriptor::TYPE_UINT32:
    case FieldDescriptor::TYPE_FIXED32:  return "std::uint32_t";
    case FieldDescriptor::TYPE_BOOL:     return "bool";
    case FieldDescriptor::TYPE_STRING:
    case FieldDescriptor::TYPE_BYTES:    return "::wolaz::string_view";
    case FieldDescriptor::TYPE_ENUM:     return QualifiedEnum(f->enum_type());
    case FieldDescriptor::TYPE_MESSAGE:
    case FieldDescriptor::TYPE_GROUP:
      return absl::StrCat("::wolaz::lazy<", QualifiedDecode(f->message_type()),
                          ">");
  }
  return "";
}

bool IsMessageLike(const FieldDescriptor* f) {
  return f->type() == FieldDescriptor::TYPE_MESSAGE ||
         f->type() == FieldDescriptor::TYPE_GROUP;
}

// The wire type a singular field of this type uses, as a wolaz enumerator.
std::string WireTypeOf(const FieldDescriptor* f) {
  switch (f->type()) {
    case FieldDescriptor::TYPE_DOUBLE:
    case FieldDescriptor::TYPE_FIXED64:
    case FieldDescriptor::TYPE_SFIXED64:
      return "::wolaz::wire_type::i64";
    case FieldDescriptor::TYPE_FLOAT:
    case FieldDescriptor::TYPE_FIXED32:
    case FieldDescriptor::TYPE_SFIXED32:
      return "::wolaz::wire_type::i32";
    case FieldDescriptor::TYPE_STRING:
    case FieldDescriptor::TYPE_BYTES:
    case FieldDescriptor::TYPE_MESSAGE:
      return "::wolaz::wire_type::len";
    case FieldDescriptor::TYPE_GROUP:
      return "::wolaz::wire_type::sgroup";
    default:
      return "::wolaz::wire_type::varint";
  }
}

bool IsPackable(const FieldDescriptor* f) {
  switch (f->type()) {
    case FieldDescriptor::TYPE_STRING:
    case FieldDescriptor::TYPE_BYTES:
    case FieldDescriptor::TYPE_MESSAGE:
    case FieldDescriptor::TYPE_GROUP:
      return false;
    default:
      return true;
  }
}

// ---------------------------------------------------------------------------
// Collecting the types in a file, nested types flattened out
// ---------------------------------------------------------------------------

void CollectMessages(const Descriptor* d, std::vector<const Descriptor*>* out) {
  out->push_back(d);
  for (int i = 0; i < d->nested_type_count(); ++i) {
    CollectMessages(d->nested_type(i), out);
  }
}

void CollectEnums(const Descriptor* d, std::vector<const EnumDescriptor*>* out) {
  for (int i = 0; i < d->enum_type_count(); ++i) out->push_back(d->enum_type(i));
  for (int i = 0; i < d->nested_type_count(); ++i) {
    CollectEnums(d->nested_type(i), out);
  }
}

std::vector<const Descriptor*> AllMessages(const FileDescriptor* f) {
  std::vector<const Descriptor*> out;
  for (int i = 0; i < f->message_type_count(); ++i) {
    CollectMessages(f->message_type(i), &out);
  }
  return out;
}

std::vector<const EnumDescriptor*> AllEnums(const FileDescriptor* f) {
  std::vector<const EnumDescriptor*> out;
  for (int i = 0; i < f->enum_type_count(); ++i) out.push_back(f->enum_type(i));
  for (int i = 0; i < f->message_type_count(); ++i) {
    CollectEnums(f->message_type(i), &out);
  }
  return out;
}

// Fields in field-number order, the order generated structs list them in.
std::vector<const FieldDescriptor*> FieldsInNumberOrder(const Descriptor* d) {
  std::vector<const FieldDescriptor*> fields;
  for (int i = 0; i < d->field_count(); ++i) fields.push_back(d->field(i));
  std::sort(fields.begin(), fields.end(),
            [](const FieldDescriptor* a, const FieldDescriptor* b) {
              return a->number() < b->number();
            });
  return fields;
}

// The field's declaration as written in .proto, for the generated comments.
std::string ProtoTypeName(const FieldDescriptor* f) {
  switch (f->type()) {
    case FieldDescriptor::TYPE_MESSAGE:
    case FieldDescriptor::TYPE_GROUP:
      return std::string(f->message_type()->full_name());
    case FieldDescriptor::TYPE_ENUM:
      return std::string(f->enum_type()->full_name());
    default:
      return std::string(f->type_name());
  }
}

std::string ProtoDeclaration(const FieldDescriptor* f) {
  std::string type;
  if (f->is_map()) {
    type = absl::StrCat("map<", ProtoTypeName(f->message_type()->map_key()),
                        ", ", ProtoTypeName(f->message_type()->map_value()),
                        ">");
  } else {
    type = absl::StrCat(f->is_repeated() ? "repeated " : "", ProtoTypeName(f));
  }
  return absl::StrCat(type, " ", f->name(), " = ", f->number(), ";");
}

// The comment for a field's generated member: its declaration in the .proto
// file, then its comments from there.
std::string FieldComment(const FieldDescriptor* f) {
  return SourceComment(f, ProtoDeclaration(f), "  ");
}

// Names that generated code declares in each `decode` namespace, which a
// message or enum must therefore not have.
bool IsGeneratedNamespaceMember(absl::string_view name) {
  return name == "parse" || name == "field_number";
}

// Whether parse() keeps a field_span for field `f`: where its records are, so
// that its subrange or lazy need not walk the rest of the message later.
bool HasSpan(const FieldDescriptor* f) {
  return f->is_repeated() || IsMessageLike(f);
}

// The name of the local holding field `f`'s field_span in parse(). parse()'s
// other locals and parameters have no `_span` suffix, and field names are
// distinct, so this collides with nothing.
std::string SpanName(const MessageNames& names, const FieldDescriptor* f) {
  return absl::StrCat(names.field.at(f), "_span");
}

// The statements that decode one occurrence of field `f` of message `d`. The
// occurrence's tag is in `tag` and started at `tag_start`, and the cursor `in`
// is just past it.
std::vector<std::string> FieldBody(const Descriptor* d,
                                   const FieldDescriptor* f,
                                   const MessageNames& names) {
  const std::string& fname = names.field.at(f);
  const std::string number =
      absl::StrCat("field_number::", FlatName(d), "::", fname);
  const std::string codec = CodecOf(f);
  const bool group = f->type() == FieldDescriptor::TYPE_GROUP;

  std::vector<std::string> b;
  // Records this occurrence, holding `elements` elements, in the field's span.
  const auto add_to_span = [&b, &names, f](absl::string_view elements) {
    b.push_back(absl::StrCat("  ", SpanName(names, f),
                             ".add(tag_start, in.position(), ", elements,
                             ");"));
  };
  const auto add_validated_to_span = [&b, &names, f, &number](
                                         absl::string_view count) {
    b.push_back(absl::StrCat(
        "  ", SpanName(names, f), ".add_validated(bytes, ", number,
        ", tag_start, in.position(), *", count, ");"));
  };
  // `if (failed) { return ::wolaz::err::<error>; }`, indented one level.
  const auto fail_if = [&b](absl::string_view failed, absl::string_view error) {
    b.push_back(absl::StrCat("  if (", failed, ") {"));
    b.push_back(absl::StrCat("    return ::wolaz::err::", error, ";"));
    b.push_back("  }");
  };
  const auto read_len_delim = [&b, &fail_if](absl::string_view var) {
    b.push_back(absl::StrCat("  const ::wolaz::optional<::wolaz::string_view> ",
                             var, "{in.read_len_delim()};"));
    fail_if(absl::StrCat("!", var, ".has_value()"), "bad_length");
  };

  if (f->is_repeated()) {
    // Validate and count, but do not store: the subrange reads these again
    // lazily, from the span recorded here.
    if (IsPackable(f)) {
      b.push_back("if (tag.wire == ::wolaz::wire_type::len) {");
      read_len_delim("run");
      b.push_back(absl::StrCat(
          "  const ::wolaz::optional<::wolaz::detail::validated_packed_count<",
          codec, ">> count{::wolaz::detail::count_packed_validated<", codec,
          ">(*run)};"));
      fail_if("!count.has_value()", "truncated");
      add_validated_to_span("count");
      b.push_back(
          absl::StrCat("} else if (tag.wire == ", WireTypeOf(f), ") {"));
      fail_if(absl::StrCat("!", codec, "::read(in).has_value()"), "truncated");
      add_to_span("1U");
    } else {
      b.push_back(absl::StrCat("if (tag.wire == ", WireTypeOf(f), ") {"));
      if (group) {
        fail_if("!in.read_group(tag.field, depth).has_value()",
                "unbalanced_group");
      } else if (ValidatesUtf8(f)) {
        read_len_delim("value");
        fail_if("!::wolaz::is_valid_utf8(*value)", "invalid_utf8");
      } else {
        fail_if("!in.read_len_delim().has_value()", "bad_length");
      }
      add_to_span("1U");
    }
  } else {
    b.push_back(absl::StrCat("if (tag.wire == ", WireTypeOf(f), ") {"));
    if (IsMessageLike(f)) {
      if (group) {
        b.push_back("  const ::wolaz::optional<::wolaz::string_view> body{"
                    "in.read_group(tag.field, depth)};");
        fail_if("!body.has_value()", "unbalanced_group");
      } else {
        read_len_delim("body");
      }
      // The final occurrence is what get() hands back. A singular message
      // field may legally appear more than once, in which case the
      // occurrences merge; if this one does, parse() gives the lazy the span
      // holding all of them after the loop.
      b.push_back(absl::StrCat("  msg.", fname, " = ", DecodeValueType(f),
                               "{*body, depth + 1};"));
      add_to_span("1U");
    } else {
      if (ValidatesUtf8(f)) {
        read_len_delim("value");
        fail_if("!::wolaz::is_valid_utf8(*value)", "invalid_utf8");
      } else if ((f->type() == FieldDescriptor::TYPE_STRING) ||
                 (f->type() == FieldDescriptor::TYPE_BYTES)) {
        read_len_delim("value");
      } else {
        b.push_back(absl::StrCat("  const ::wolaz::optional<",
                                 DecodeValueType(f), "> value{", codec,
                                 "::read(in)};"));
        fail_if("!value.has_value()", "truncated");
      }
      b.push_back(absl::StrCat("  msg.", fname, " = value;"));
    }
    if (const OneofDescriptor* oneof = f->real_containing_oneof()) {
      b.push_back(absl::StrCat("  msg.", names.oneof_case.at(oneof), " = ",
                               FlatName(d), "::", names.oneof.at(oneof),
                               "::", fname, ";"));
    }
  }
  b.push_back("} else if (!in.skip_field(tag, depth)) {");
  b.push_back("  return ::wolaz::err::bad_wire_type;");
  b.push_back("} else {");
  b.push_back(
      "  // A wire type this field cannot have: skipped as undeclared.");
  b.push_back("}");
  return b;
}

// ---------------------------------------------------------------------------
// Encoders
// ---------------------------------------------------------------------------

// An encoder class has its message's name, in the `encode` namespace rather
// than `decode`: `encode::RoadPart` encodes what `decode::RoadPart`
// decodes.
std::string EncoderName(const Descriptor* d) { return FlatName(d); }

std::string QualifiedEncoder(const Descriptor* d) {
  const std::string ns = NamespaceOf(d->file());
  return ns.empty() ? absl::StrCat("::encode::", EncoderName(d))
                    : absl::StrCat("::", ns, "::encode::", EncoderName(d));
}

// The names of an encoder's methods. A field's setter has the field's name;
// a repeated field also has `<name>_add`, and a map `<name>_put`. None may
// have the class's own name, which would declare a constructor, so a field
// named like its message gets a suffix on its setter.
struct EncoderNames {
  std::map<const FieldDescriptor*, std::string> set;
  std::map<const FieldDescriptor*, std::string> add;
  std::map<const FieldDescriptor*, std::string> put;
};

EncoderNames EncoderNamesOf(const Descriptor* d, const MessageNames& names) {
  Scope scope;
  scope.Claim(EncoderName(d));
  scope.Claim("encoder_context");
  scope.Claim("out_");
  scope.Claim("ctx_");
  EncoderNames out;
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    out.set[f] = scope.Claim(names.field.at(f));
  }
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    if (f->is_repeated()) {
      out.add[f] = scope.Claim(absl::StrCat(names.field.at(f), "_add"));
    }
    if (f->is_map()) {
      out.put[f] = scope.Claim(absl::StrCat(names.field.at(f), "_put"));
    }
  }
  return out;
}

// Whether a singular field is written even when it holds its type's default.
// A field without presence (a proto3 singular field, say) is not, as stock
// protobuf does not write it; map entries always write their key and value.
bool WritesDefault(const FieldDescriptor* f) {
  return f->has_presence() || f->containing_type()->options().map_entry();
}

std::string FillType(const Descriptor* d) {
  return absl::StrCat("::wolaz::function_ref<void(", QualifiedEncoder(d),
                      "&)>");
}

// Encoder contexts
//
// Each encoder class has an `encoder_context` type: a wolaz::len_width for
// each of its LEN fields, and the encoder_context of each submessage field's
// message. A cycle of messages that refer to each other (including a message
// with a field of its own type) cannot hold each other's contexts by value,
// since the type would contain itself, so a cycle shares one context type:
// the len_widths of all its messages' LEN fields, and the contexts of
// submessages outside the cycle. A recursive field passes on the context it
// was given. The cycle's first message defines the type and the others alias
// it, so every class still has an `encoder_context`.
//
// A cycle cannot span files, since imports cannot, so this is per file.

// Whether field `f` is written as a LEN record, whose length prefix needs a
// width guess: a submessage, a map entry, or a packed repeated scalar.
bool NeedsWidth(const FieldDescriptor* f) {
  return IsMessageLike(f) ? (f->type() != FieldDescriptor::TYPE_GROUP)
                          : (f->is_repeated() && f->is_packed());
}

// Whether a message's encoder methods use its context: they do if it has a
// field that needs a width guess or a submessage context.
bool UsesContext(const Descriptor* d) {
  for (int i = 0; i < d->field_count(); ++i) {
    if (NeedsWidth(d->field(i)) || IsMessageLike(d->field(i))) return true;
  }
  return false;
}

// Where one field's guesses live, as seen from inside its encoder class.
struct FieldContext {
  std::string width;    // the context member holding its len_width
  std::string context;  // the context to hand its submessage's encoder
};

struct ContextLayout {
  // The file's messages in groups, each a cycle or a single message, with
  // every group after the groups it refers to.
  std::vector<std::vector<const Descriptor*>> groups;
  // Each message's group's first message, which defines the context type.
  std::map<const Descriptor*, const Descriptor*> owner;
  // The members of each defined context type: (type, name).
  std::map<const Descriptor*, std::vector<std::pair<std::string, std::string>>>
      members;
  std::map<const FieldDescriptor*, FieldContext> fields;
};

// Tarjan's strongly connected components, over "has a submessage field of
// type" within the file. Components come out dependencies first.
class CycleFinder {
 public:
  explicit CycleFinder(const std::vector<const Descriptor*>& messages)
      : messages_(messages) {
    for (const Descriptor* d : messages_) {
      if (index_.count(d) == 0) Visit(d);
    }
  }
  std::vector<std::vector<const Descriptor*>> groups;

 private:
  void Visit(const Descriptor* d) {
    index_[d] = low_[d] = next_++;
    stack_.push_back(d);
    on_stack_.insert(d);
    for (int i = 0; i < d->field_count(); ++i) {
      const FieldDescriptor* f = d->field(i);
      if (!IsMessageLike(f) || f->message_type()->file() != d->file()) continue;
      const Descriptor* sub = f->message_type();
      if (index_.count(sub) == 0) {
        Visit(sub);
        low_[d] = std::min(low_[d], low_[sub]);
      } else if (on_stack_.count(sub) != 0) {
        low_[d] = std::min(low_[d], index_[sub]);
      }
    }
    if (low_[d] == index_[d]) {
      std::vector<const Descriptor*> group;
      const Descriptor* member = nullptr;
      do {
        member = stack_.back();
        stack_.pop_back();
        on_stack_.erase(member);
        group.push_back(member);
      } while (member != d);
      // In file order, so the output does not depend on the visiting order.
      std::sort(group.begin(), group.end(),
                [this](const Descriptor* a, const Descriptor* b) {
                  return Position(a) < Position(b);
                });
      groups.push_back(group);
    }
  }
  size_t Position(const Descriptor* d) const {
    return static_cast<size_t>(
        std::find(messages_.begin(), messages_.end(), d) - messages_.begin());
  }

  const std::vector<const Descriptor*>& messages_;
  std::map<const Descriptor*, int> index_;
  std::map<const Descriptor*, int> low_;
  std::vector<const Descriptor*> stack_;
  std::set<const Descriptor*> on_stack_;
  int next_ = 0;
};

ContextLayout ContextLayoutOf(const std::vector<const Descriptor*>& messages) {
  ContextLayout layout;
  layout.groups = CycleFinder(messages).groups;
  for (const std::vector<const Descriptor*>& group : layout.groups) {
    const Descriptor* owner = group.front();
    const std::set<const Descriptor*> in_group(group.begin(), group.end());
    // A shared context prefixes each member with its message's name.
    const bool shared = group.size() > 1;
    Scope scope;
    std::vector<std::pair<std::string, std::string>>& members =
        layout.members[owner];
    for (const Descriptor* d : group) {
      layout.owner[d] = owner;
      const MessageNames names = NamesOf(d);
      const std::string prefix = shared ? absl::StrCat(FlatName(d), "_") : "";
      for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
        FieldContext fc;
        const std::string base = absl::StrCat(prefix, names.field.at(f));
        if (NeedsWidth(f)) {
          fc.width = scope.Claim(absl::StrCat(base, "_width"));
          members.emplace_back("::wolaz::len_width", fc.width);
        }
        if (IsMessageLike(f)) {
          const Descriptor* sub = f->message_type();
          if (in_group.count(sub) != 0) {
            fc.context = "*ctx_";  // the same context type: pass it on
          } else {
            const std::string name = scope.Claim(base);
            members.emplace_back(
                absl::StrCat(QualifiedEncoder(sub), "::encoder_context"),
                name);
            fc.context = absl::StrCat("ctx_->", name);
          }
        }
        layout.fields[f] = fc;
      }
    }
  }
  return layout;
}

// ---------------------------------------------------------------------------
// Generator
// ---------------------------------------------------------------------------

class WolazGenerator : public CodeGenerator {
 public:
  bool Generate(const FileDescriptor* file, const std::string& /*parameter*/,
                GeneratorContext* context, std::string* error) const override {
    // Services describe RPC, not wire encoding; nothing is emitted for them.
    for (const Descriptor* d : AllMessages(file)) {
      if (IsGeneratedNamespaceMember(FlatName(d))) {
        *error = absl::StrCat("message ", d->full_name(),
                              ": wolaz generates a member of the same name");
        return false;
      }
    }
    for (const EnumDescriptor* e : AllEnums(file)) {
      if (IsGeneratedNamespaceMember(FlatName(e))) {
        *error = absl::StrCat("enum ", e->full_name(),
                              ": wolaz generates a member of the same name");
        return false;
      }
    }

    std::unique_ptr<google::protobuf::io::ZeroCopyOutputStream> out(
        context->Open(HeaderName(file)));
    Printer p(out.get(), '$');
    WriteHeader(file, &p);
    if (p.failed()) {
      *error = "failed writing generated header";
      return false;
    }
    return true;
  }

  uint64_t GetSupportedFeatures() const override {
    return FEATURE_PROTO3_OPTIONAL | FEATURE_SUPPORTS_EDITIONS;
  }
  google::protobuf::Edition GetMinimumEdition() const override {
    return google::protobuf::Edition::EDITION_PROTO2;
  }
  google::protobuf::Edition GetMaximumEdition() const override {
    return google::protobuf::Edition::EDITION_2023;
  }

 private:
  void WriteHeader(const FileDescriptor* file, Printer* p) const;
  void WriteEnum(const EnumDescriptor* e, Printer* p) const;
  void WriteDecodeStruct(const Descriptor* d, Printer* p) const;
  void WriteFieldNumbers(const Descriptor* d, Printer* p) const;
  void WriteDecodeParse(const Descriptor* d, Printer* p) const;
  void WriteEncoderClass(const Descriptor* d, const ContextLayout& layout,
                         Printer* p) const;
  void WriteEncoderMethods(const Descriptor* d, const ContextLayout& layout,
                           Printer* p) const;
};

void WolazGenerator::WriteHeader(const FileDescriptor* file, Printer* p) const {
  const std::string guard = IncludeGuard(file);

  p->Print(
      "// Generated by protoc-gen-wolaz. DO NOT EDIT.\n"
      "// source: $file$\n"
      "\n"
      "#ifndef $guard$\n"
      "#define $guard$\n"
      "\n"
      "// C++14.\n"
      "\n"
      "#include <wolaz.hpp>\n"
      "\n"
      "#include <cstddef>\n"
      "#include <cstdint>\n"
      "#include <initializer_list>\n"
      "\n",
      "file", file->name(), "guard", guard);

  for (int i = 0; i < file->dependency_count(); ++i) {
    p->Print("#include \"$dep$\"\n", "dep", HeaderName(file->dependency(i)));
  }
  if (file->dependency_count() > 0) p->Print("\n");

  const std::vector<std::string> ns = NamespaceParts(file);
  for (const std::string& part : ns) {
    p->Print("namespace $ns$ {\n", "ns", part);
  }
  if (!ns.empty()) p->Print("\n");

  // Everything wolaz generates lives in a nested `decode` namespace, enums
  // included. Stock protobuf generates into the package namespace itself, so
  // the two never define the same name and both can be included together.
  //
  // Enums come first: decode structs refer to them by value.
  const std::vector<const EnumDescriptor*> enums = AllEnums(file);
  if (!enums.empty()) {
    p->Print("namespace decode {\n\n");
    for (const EnumDescriptor* e : enums) WriteEnum(e, p);
    p->Print("}  // namespace decode\n\n");
  }

  const std::vector<const Descriptor*> messages = AllMessages(file);

  // Forward declarations, so that mutually recursive messages can name each
  // other regardless of declaration order. Map entries are included: they are
  // synthetic in the schema but real on the wire, and a map field refers to
  // its entry type from inside the enclosing message.
  if (!messages.empty()) {
    p->Print("namespace decode {\n");
    for (const Descriptor* d : messages) {
      p->Print("struct $name$;\n", "name", FlatName(d));
    }
    p->Print("}  // namespace decode\n\n");
  }

  p->Print("namespace decode {\n\n");
  for (const Descriptor* d : messages) WriteDecodeStruct(d, p);
  p->Print("}  // namespace decode\n\n");

  // Every field's number as a named constant, one namespace per message.
  const bool any_fields =
      std::any_of(messages.begin(), messages.end(),
                  [](const Descriptor* d) { return d->field_count() > 0; });
  if (any_fields) {
    p->Print("namespace decode {\nnamespace field_number {\n\n");
    for (const Descriptor* d : messages) WriteFieldNumbers(d, p);
    p->Print("}  // namespace field_number\n}  // namespace decode\n\n");
  }

  p->Print("namespace decode {\n\n");
  for (const Descriptor* d : messages) WriteDecodeParse(d, p);
  p->Print("}  // namespace decode\n\n");

  // Encoders, in a nested `encode` namespace: declared first, since a
  // submessage method names the submessage's encoder, then defined.
  if (!messages.empty()) {
    p->Print("namespace encode {\n");
    for (const Descriptor* d : messages) {
      p->Print("class $name$;\n", "name", EncoderName(d));
    }
    p->Print("}  // namespace encode\n\n");
    // Classes are defined dependencies first: a context holds its
    // submessages' contexts by value, which must be complete.
    const ContextLayout layout = ContextLayoutOf(messages);
    p->Print("namespace encode {\n\n");
    for (const std::vector<const Descriptor*>& group : layout.groups) {
      for (const Descriptor* d : group) WriteEncoderClass(d, layout, p);
    }
    for (const Descriptor* d : messages) WriteEncoderMethods(d, layout, p);
    p->Print("}  // namespace encode\n\n");
  }

  for (auto it = ns.rbegin(); it != ns.rend(); ++it) {
    p->Print("}  // namespace $ns$\n", "ns", *it);
  }

  p->Print("\n#endif  // $guard$\n", "guard", guard);
}

void WolazGenerator::WriteEnum(const EnumDescriptor* e, Printer* p) const {
  const std::string name = FlatName(e);
  const std::vector<std::string> values = ValueNamesOf(e);
  p->Print("// $full$\nenum class $name$ : std::int32_t {\n", "full",
           e->full_name(), "name", name);
  // Aliases are permitted in proto, so the same number can appear twice; C++
  // enumerators tolerate that, but duplicate *names* cannot occur.
  for (int i = 0; i < e->value_count(); ++i) {
    p->Print("  $vname$ = $num$,\n", "vname", values[static_cast<size_t>(i)],
             "num", std::to_string(e->value(i)->number()));
  }
  p->Print("};\n\n");

  // Closed-enum validity, exposed for callers that want to check it. The codec
  // itself treats all enums as open and returns whatever value is on the wire,
  // where stock protobuf would divert an unknown proto2 value to its
  // unknown-field set.
  std::vector<std::string> distinct;  // one name per distinct number
  std::set<int> seen;
  for (int i = 0; i < e->value_count(); ++i) {
    if (seen.insert(e->value(i)->number()).second) {
      distinct.push_back(values[static_cast<size_t>(i)]);
    }
  }
  p->Print(
      "// True if `value` is the number of one of $name$'s values.\n"
      "inline bool $name$_IsValid(const std::int32_t value) noexcept WOLAZ_NONALLOCATING {\n",
      "name", name);
  if (distinct.size() == 1) {
    p->Print("  return value == static_cast<std::int32_t>($name$::$v$);\n",
             "name", name, "v", distinct[0]);
  } else {
    p->Print("  bool valid{false};\n  switch (value) {\n");
    for (const std::string& v : distinct) {
      p->Print("    case static_cast<std::int32_t>($name$::$v$):\n", "name",
               name, "v", v);
    }
    p->Print(
        "      valid = true;\n"
        "      break;\n"
        "    default:\n"
        "      break;\n"
        "  }\n"
        "  return valid;\n");
  }
  p->Print("}\n\n");
}

void WolazGenerator::WriteDecodeStruct(const Descriptor* d, Printer* p) const {
  const std::string name = FlatName(d);
  const MessageNames names = NamesOf(d);
  p->Print("$comment$struct $name$ {\n", "comment", MessageComment(d), "name",
           name);

  bool first = true;
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    if (!first) p->Print("\n");
    first = false;
    const std::string& fname = names.field.at(f);
    p->Print("$comment$", "comment", FieldComment(f));
    if (f->is_repeated()) {
      p->Print("  ::wolaz::subrange<$codec$> $fname${};\n", "codec", CodecOf(f),
               "fname", fname);
    } else if (IsMessageLike(f)) {
      // Already an optional-shaped handle; no extra optional needed.
      p->Print("  $type$ $fname${};\n", "type", DecodeValueType(f), "fname",
               fname);
    } else {
      p->Print("  ::wolaz::optional<$type$> $fname${};\n", "type",
               DecodeValueType(f), "fname", fname);
    }
  }

  // One discriminator per oneof. Protobuf resolves a oneof by wire order: the
  // last member on the wire wins, and that is not necessarily the one with the
  // highest field number, so the winner has to be recorded during the parse.
  //
  // The discriminator's type is an enum class named after the oneof, with one
  // enumerator per member, valued by field number.
  for (int i = 0; i < d->real_oneof_decl_count(); ++i) {
    const OneofDescriptor* oneof = d->oneof_decl(i);
    const std::string& oname = names.oneof.at(oneof);
    p->Print(
        "\n"
        "  // Which member of oneof `$proto$` was set: the last one on the wire.\n"
        "  enum class $oneof$ : std::uint32_t {\n"
        "    $not_set$ = 0U,\n",
        "proto", oneof->name(), "oneof", oname, "not_set",
        names.not_set.at(oneof));
    for (int j = 0; j < oneof->field_count(); ++j) {
      p->Print("    $fname$ = $num$U,\n", "fname",
               names.field.at(oneof->field(j)), "num",
               std::to_string(oneof->field(j)->number()));
    }
    p->Print(
        "  };\n"
        "  $oneof$ $case${$oneof$::$not_set$};\n",
        "oneof", oname, "case", names.oneof_case.at(oneof), "not_set",
        names.not_set.at(oneof));
  }

  p->Print("};\n\n");
}

void WolazGenerator::WriteFieldNumbers(const Descriptor* d, Printer* p) const {
  if (d->field_count() == 0) return;
  const MessageNames names = NamesOf(d);
  p->Print("namespace $name$ {\n", "name", FlatName(d));
  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    p->Print("constexpr std::uint32_t $fname${$num$U};\n", "fname",
             names.field.at(f), "num", std::to_string(f->number()));
  }
  p->Print("}  // namespace $name$\n\n", "name", FlatName(d));
}

void WolazGenerator::WriteDecodeParse(const Descriptor* d, Printer* p) const {
  const std::string name = FlatName(d);
  const MessageNames names = NamesOf(d);
  const std::vector<const FieldDescriptor*> fields = FieldsInNumberOrder(d);

  // parse
  //
  // A single pass fills the singular fields and validates everything else at
  // this level. Repeated fields are not materialised -- the subrange re-reads
  // them on demand -- but each element is still read and discarded here so
  // that malformed data is reported by parse() rather than surfacing much
  // later in the middle of an iteration. Submessages are only delimited;
  // lazy::get() decodes them, so parse() never calls another parse().
  //
  // While walking, parse() notes each repeated and submessage field's span:
  // where its first record starts and its last record ends, and how many
  // records and elements it has. The subrange or lazy is built from that, so
  // it reads only its own span later. See DEVELOPMENT.md.
  p->Print(
      "// Decodes a $full$ from `bytes`, the body of a message at nesting\n"
      "// depth `depth`. Fields the message does not declare are skipped.\n"
      "// Submessages are only delimited, not decoded: decode each with its\n"
      "// lazy::get(). Called by wolaz::decode() and lazy::get().\n"
      "inline ::wolaz::expected<$name$> parse(\n"
      "    const ::wolaz::type_tag<$name$>, const ::wolaz::string_view bytes,\n"
      "    const std::int32_t depth) noexcept WOLAZ_NONALLOCATING {\n"
      "  if (depth > ::wolaz::max_recursion_depth) {\n"
      "    return ::wolaz::err::recursion_limit;\n"
      "  }\n"
      "  $name$ msg{};\n",
      "full", d->full_name(), "name", name);

  const bool any_span = std::any_of(fields.begin(), fields.end(), HasSpan);
  for (const FieldDescriptor* f : fields) {
    if (HasSpan(f)) {
      p->Print("  ::wolaz::field_span $span${};\n", "span", SpanName(names, f));
    }
  }

  p->Print("  ::wolaz::cursor in{bytes};\n");
  if (any_span) p->Print("  std::size_t tag_start{in.position()};\n");
  p->Print(
      "  ::wolaz::field_tag tag{in.read_tag()};\n"
      "  while (tag.status == ::wolaz::tag_status::ok) {\n");

  const auto print_lines = [p](const std::vector<std::string>& lines,
                               absl::string_view indent) {
    for (const std::string& line : lines) {
      p->PrintRaw(absl::StrCat(indent, line, "\n"));
    }
  };
  const std::vector<std::string> skip = {
      "if (!in.skip_field(tag, depth)) {",
      "  return ::wolaz::err::bad_wire_type;",
      "}",
  };

  if (fields.empty()) {
    print_lines(skip, "    ");
  } else if (fields.size() == 1) {
    // A switch needs at least two cases besides the default (AUTOSAR A6-4-1).
    const FieldDescriptor* f = fields[0];
    p->Print("    if (tag.field == field_number::$name$::$fname$) {\n", "name",
             name, "fname", names.field.at(f));
    print_lines(FieldBody(d, f, names), "      ");
    p->Print(
        "    } else if (!in.skip_field(tag, depth)) {\n"
        "      return ::wolaz::err::bad_wire_type;\n"
        "    } else {\n"
        "      // Skipped an undeclared field.\n"
        "    }\n");
  } else {
    p->Print("    switch (tag.field) {\n");
    for (const FieldDescriptor* f : fields) {
      p->Print("      case field_number::$name$::$fname$: {\n", "name", name,
               "fname", names.field.at(f));
      print_lines(FieldBody(d, f, names), "        ");
      p->Print(
          "        break;\n"
          "      }\n");
    }
    p->Print("      default: {\n");
    print_lines(skip, "        ");
    p->Print(
        "        break;\n"
        "      }\n"
        "    }\n");
  }

  if (any_span) p->Print("    tag_start = in.position();\n");
  p->Print(
      "    tag = in.read_tag();\n"
      "  }\n"
      "  if (tag.status == ::wolaz::tag_status::malformed) {\n"
      "    return ::wolaz::err::bad_tag;\n"
      "  }\n");

  // Each repeated field reads only its span, and knows its size. A singular
  // message field that occurred more than once is given the span holding all
  // its occurrences, for lazy::for_each_occurrence().
  for (const FieldDescriptor* f : fields) {
    const std::string& fname = names.field.at(f);
    if (f->is_repeated()) {
      p->Print(
          "  msg.$fname$ = ::wolaz::subrange<$codec$>{\n"
          "      bytes, field_number::$name$::$fname$, depth, $span$};\n",
          "fname", fname, "codec", CodecOf(f), "name", name, "span",
          SpanName(names, f));
    } else if (IsMessageLike(f)) {
      p->Print(
          "  if ($span$.records() > 1U) {\n"
          "    msg.$fname$ = $type${$span$.of(bytes),\n"
          "        field_number::$name$::$fname$, depth + 1, $group$,\n"
          "        msg.$fname$.bytes()};\n"
          "  }\n",
          "span", SpanName(names, f), "fname", fname, "type",
          DecodeValueType(f), "name", name, "group",
          f->type() == FieldDescriptor::TYPE_GROUP ? "true" : "false");
    }
  }
  p->Print(
      "  return msg;\n"
      "}\n\n");
}

void WolazGenerator::WriteEncoderClass(const Descriptor* d,
                                       const ContextLayout& layout,
                                       Printer* p) const {
  const MessageNames names = NamesOf(d);
  const EncoderNames methods = EncoderNamesOf(d, names);
  p->Print(
      "$comment$"
      "class $name$ final {\n"
      " public:\n",
      "comment", MessageComment(d), "name", EncoderName(d));

  const Descriptor* owner = layout.owner.at(d);
  if (owner == d) {
    p->Print(
        "  // The LEN prefix width guesses for this message's fields, and the\n"
        "  // contexts of its submessages. Keep one per stream of similar\n"
        "  // messages.\n"
        "  struct encoder_context {\n");
    for (const auto& member : layout.members.at(d)) {
      p->Print("    $type$ $name${};\n", "type", member.first, "name",
               member.second);
    }
    p->Print("  };\n\n");
  } else {
    p->Print(
        "  // Shared by the messages that refer to each other in a cycle with\n"
        "  // $owner$: see $owner$::encoder_context.\n"
        "  using encoder_context = $qualified$::encoder_context;\n\n",
        "owner", EncoderName(owner), "qualified", QualifiedEncoder(owner));
  }
  // A message with no LEN fields needs nothing from its context, and one
  // with no fields at all writes nothing, so its class keeps no pointer to
  // them, which compilers would warn is unused.
  if (UsesContext(d)) {
    p->Print(
        "  $name$(::wolaz::writer& out, encoder_context& context) noexcept WOLAZ_NONALLOCATING\n"
        "      : out_{&out}, ctx_{&context} {}\n",
        "name", EncoderName(d));
  } else if (d->field_count() > 0) {
    p->Print(
        "  $name$(::wolaz::writer& out, encoder_context&) noexcept WOLAZ_NONALLOCATING\n"
        "      : out_{&out} {}\n",
        "name", EncoderName(d));
  } else {
    p->Print("  $name$(::wolaz::writer&, encoder_context&) noexcept WOLAZ_NONALLOCATING {}\n",
             "name", EncoderName(d));
  }

  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    const std::string& fname = methods.set.at(f);
    p->Print("\n$comment$", "comment", FieldComment(f));
    if (f->is_map()) {
      const Descriptor* entry = f->message_type();
      const FieldDescriptor* key = entry->map_key();
      const FieldDescriptor* value = entry->map_value();
      p->Print("  void $add$(const $fill$ fill);\n", "add", methods.add.at(f),
               "fill", FillType(entry));
      if (IsMessageLike(value)) {
        p->Print("  void $put$(const $k$ key, const $fill$ value);\n", "put",
                 methods.put.at(f), "k", DecodeValueType(key), "fill",
                 FillType(value->message_type()));
      } else {
        p->Print("  void $put$(const $k$ key, const $v$ value) noexcept WOLAZ_NONALLOCATING;\n",
                 "put", methods.put.at(f), "k", DecodeValueType(key), "v",
                 DecodeValueType(value));
      }
    } else if (f->is_repeated() && IsMessageLike(f)) {
      p->Print("  void $add$(const $fill$ fill);\n", "add", methods.add.at(f),
               "fill", FillType(f->message_type()));
    } else if (f->is_repeated()) {
      const std::string type = DecodeValueType(f);
      const std::string write =
          f->is_packed()
              ? absl::StrCat("out_->write_packed<", CodecOf(f), ">(",
                             f->number(), "U, ctx_->",
                             layout.fields.at(f).width, ", values);")
              : absl::StrCat("out_->write_expanded<", CodecOf(f), ">(",
                             f->number(), "U, values);");
      // Separates the field's own comments, if it has any, from these.
      if (FieldComment(f).find('\n') + 1 < FieldComment(f).size()) {
        p->Print("  //\n");
      }
      p->Print(
          "  // Writes every element of `values`, $how$.\n"
          "  template <class Range>\n"
          "  void $f$(const Range& values) {\n"
          "    $write$\n"
          "  }\n"
          "  void $f$(const std::initializer_list<$t$> values) {\n"
          "    $write$\n"
          "  }\n"
          "  // Writes one element, as a record of its own.\n"
          "  void $add$(const $t$ value) noexcept WOLAZ_NONALLOCATING;\n",
          "how", f->is_packed() ? "as one packed record" : "one record each",
          "f", fname, "write", write, "t", type, "add", methods.add.at(f));
    } else if (IsMessageLike(f)) {
      p->Print("  void $f$(const $fill$ fill);\n", "f", fname, "fill",
               FillType(f->message_type()));
    } else {
      p->Print("  void $f$(const $t$ value) noexcept WOLAZ_NONALLOCATING;\n", "f", fname, "t",
               DecodeValueType(f));
    }
  }

  if (d->field_count() > 0) {
    p->Print(
        "\n"
        " private:\n"
        "  ::wolaz::writer* out_;\n");
  }
  if (UsesContext(d)) p->Print("  encoder_context* ctx_;\n");
  p->Print("};\n\n");
}

void WolazGenerator::WriteEncoderMethods(const Descriptor* d,
                                         const ContextLayout& layout,
                                         Printer* p) const {
  const MessageNames names = NamesOf(d);
  const EncoderNames methods = EncoderNamesOf(d, names);
  const std::string cls = EncoderName(d);

  // The body of a submessage method: writes `fill`'s fields as one record.
  const auto submessage = [p, &layout](const FieldDescriptor* f,
                                       const Descriptor* sub,
                                       absl::string_view fill) {
    const FieldContext& fc = layout.fields.at(f);
    if (f->type() == FieldDescriptor::TYPE_GROUP) {
      p->Print(
          "  out_->write_tag($n$U, ::wolaz::wire_type::sgroup);\n"
          "  $enc$ sub{*out_, $ctx$};\n"
          "  $fill$(sub);\n"
          "  out_->write_tag($n$U, ::wolaz::wire_type::egroup);\n",
          "n", std::to_string(f->number()), "enc", QualifiedEncoder(sub),
          "ctx", fc.context, "fill", fill);
    } else {
      p->Print(
          "  const ::wolaz::len_mark mark{out_->begin_len($n$U, ctx_->$w$)};\n"
          "  $enc$ sub{*out_, $ctx$};\n"
          "  $fill$(sub);\n"
          "  out_->end_len(mark);\n",
          "n", std::to_string(f->number()), "w", fc.width, "enc",
          QualifiedEncoder(sub), "ctx", fc.context, "fill", fill);
    }
  };

  for (const FieldDescriptor* f : FieldsInNumberOrder(d)) {
    const std::string& fname = methods.set.at(f);
    const std::string n = std::to_string(f->number());
    if (f->is_map()) {
      const Descriptor* entry = f->message_type();
      const EncoderNames entry_methods = EncoderNamesOf(entry, NamesOf(entry));
      const FieldDescriptor* key = entry->map_key();
      const FieldDescriptor* value = entry->map_value();
      p->Print("inline void $cls$::$add$(const $fill$ fill) {\n", "cls", cls,
               "add", methods.add.at(f), "fill", FillType(entry));
      submessage(f, entry, "fill");
      p->Print("}\n\n");
      if (IsMessageLike(value)) {
        p->Print(
            "inline void $cls$::$put$(const $k$ key, const $fill$ value) {\n",
            "cls", cls, "put", methods.put.at(f), "k", DecodeValueType(key),
            "fill", FillType(value->message_type()));
      } else {
        p->Print(
            "inline void $cls$::$put$(const $k$ key, const $v$ value) "
            "noexcept WOLAZ_NONALLOCATING {\n",
            "cls", cls, "put", methods.put.at(f), "k", DecodeValueType(key),
            "v", DecodeValueType(value));
      }
      p->Print(
          "  const ::wolaz::len_mark mark{out_->begin_len($n$U, ctx_->$w$)};\n"
          "  $enc$ entry{*out_, $ctx$};\n"
          "  entry.$key$(key);\n"
          "  entry.$value$(value);\n"
          "  out_->end_len(mark);\n"
          "}\n\n",
          "n", n, "w", layout.fields.at(f).width, "enc",
          QualifiedEncoder(entry), "ctx", layout.fields.at(f).context, "key",
          entry_methods.set.at(key), "value", entry_methods.set.at(value));
    } else if (f->is_repeated() && IsMessageLike(f)) {
      p->Print("inline void $cls$::$add$(const $fill$ fill) {\n", "cls", cls,
               "add", methods.add.at(f), "fill", FillType(f->message_type()));
      submessage(f, f->message_type(), "fill");
      p->Print("}\n\n");
    } else if (f->is_repeated()) {
      p->Print(
          "inline void $cls$::$add$(const $t$ value) noexcept WOLAZ_NONALLOCATING {\n"
          "  out_->write_field<$codec$>($n$U, value);\n"
          "}\n\n",
          "cls", cls, "add", methods.add.at(f), "t", DecodeValueType(f),
          "codec", CodecOf(f), "n", n);
    } else if (IsMessageLike(f)) {
      p->Print("inline void $cls$::$f$(const $fill$ fill) {\n", "cls", cls,
               "f", fname, "fill", FillType(f->message_type()));
      submessage(f, f->message_type(), "fill");
      p->Print("}\n\n");
    } else if (WritesDefault(f)) {
      p->Print(
          "inline void $cls$::$f$(const $t$ value) noexcept WOLAZ_NONALLOCATING {\n"
          "  out_->write_field<$codec$>($n$U, value);\n"
          "}\n\n",
          "cls", cls, "f", fname, "t", DecodeValueType(f), "codec",
          CodecOf(f), "n", n);
    } else {
      p->Print(
          "inline void $cls$::$f$(const $t$ value) noexcept WOLAZ_NONALLOCATING {\n"
          "  // No presence: the default value is not written.\n"
          "  if (!::wolaz::is_default_value(value)) {\n"
          "    out_->write_field<$codec$>($n$U, value);\n"
          "  }\n"
          "}\n\n",
          "cls", cls, "f", fname, "t", DecodeValueType(f), "codec",
          CodecOf(f), "n", n);
    }
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  WolazGenerator generator;
  return google::protobuf::compiler::PluginMain(argc, argv, &generator);
}
