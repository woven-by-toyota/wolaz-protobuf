// Wolaz conformance test runner (testee side), encoding with wolaz.
//
// Like wolaz_conformer.cpp, but the response is encoded by wolaz instead of
// stock protobuf: the payload is decoded with wolaz, and every decoded value
// is written straight back out with the wolaz-generated encoders. So this
// checks wolaz's decoder and encoder together, where wolaz_conformer checks
// the decoder alone.
//
//   conformance_test_runner --enforce_recommended wolaz_encode_conformer
//
// What differs from the reference implementation
//
// The decoded message is never assembled in memory, so nothing is merged:
//   - A singular message field that occurred more than once is written as one
//     record per occurrence, in wire order. A parser merges them back, so the
//     result is equivalent, but its bytes differ from stock protobuf's, which
//     writes one merged record.
//   - A map key that occurred more than once is written once per occurrence;
//     a parser keeps the last, as stock protobuf does.
//   - A value of a closed (proto2) enum that has no enumerator is written in
//     its field, where stock protobuf moves it to the unknown fields.
// The tests that compare exact bytes and see these differences are listed in
// failure_list_wolaz_encode.txt.
//
// A TestAllRequiredTypesProto2 payload with a required field missing is
// reported as a parse error, as stock parsing does; the check is written out
// by hand below, since wolaz does not enforce `required`.
//
// Unknown fields and extensions are skipped by the decoder, as in
// wolaz_conformer, and JSON and text-format requests are answered with
// `skipped`.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>

#include <wolaz.hpp>

#include "conformance/conformance.pb.h"
#include "conformance/test_protos/test_messages_edition2023.wolaz.hpp"
#include "editions/golden/test_messages_proto2_editions.wolaz.hpp"
#include "editions/golden/test_messages_proto3_editions.wolaz.hpp"
#include "google/protobuf/test_messages_proto2.wolaz.hpp"
#include "google/protobuf/test_messages_proto3.wolaz.hpp"

namespace {

using conformance::ConformanceRequest;
using conformance::ConformanceResponse;

// Decode structs (w..) and encoders (e..) for each payload message's package.
namespace wk = ::google::protobuf::decode;
namespace ek = ::google::protobuf::encode;
namespace w3 = ::protobuf_test_messages::proto3::decode;
namespace e3 = ::protobuf_test_messages::proto3::encode;
namespace w2 = ::protobuf_test_messages::proto2::decode;
namespace e2 = ::protobuf_test_messages::proto2::encode;
namespace we3 = ::protobuf_test_messages::editions::proto3::decode;
namespace ee3 = ::protobuf_test_messages::editions::proto3::encode;
namespace we2 = ::protobuf_test_messages::editions::proto2::decode;
namespace ee2 = ::protobuf_test_messages::editions::proto2::encode;
namespace wed = ::protobuf_test_messages::editions::decode;
namespace eed = ::protobuf_test_messages::editions::encode;

// Writing decoded messages with wolaz encoders.
//
// Encode(in, out, ok) writes every field of the decoded message `in` with
// encoder `out`, in field-number order, which is the order stock protobuf
// writes. `ok` becomes false if a submessage fails to decode: wolaz validates
// a submessage only when it is decoded, so that is where malformed nested
// input is found.

void Encode(const wed::ForeignMessageEdition2023& in, eed::ForeignMessageEdition2023& out, bool& ok);
void Encode(const wed::TestAllTypesEdition2023& in, eed::TestAllTypesEdition2023& out, bool& ok);
void Encode(const wed::TestAllTypesEdition2023_GroupLikeType& in, eed::TestAllTypesEdition2023_GroupLikeType& out, bool& ok);
void Encode(const wed::TestAllTypesEdition2023_NestedMessage& in, eed::TestAllTypesEdition2023_NestedMessage& out, bool& ok);
void Encode(const w2::ForeignMessageProto2& in, e2::ForeignMessageProto2& out, bool& ok);
void Encode(const we2::ForeignMessageProto2& in, ee2::ForeignMessageProto2& out, bool& ok);
void Encode(const w2::TestAllRequiredTypesProto2& in, e2::TestAllRequiredTypesProto2& out, bool& ok);
void Encode(const we2::TestAllRequiredTypesProto2& in, ee2::TestAllRequiredTypesProto2& out, bool& ok);
void Encode(const w2::TestAllRequiredTypesProto2_Data& in, e2::TestAllRequiredTypesProto2_Data& out, bool& ok);
void Encode(const we2::TestAllRequiredTypesProto2_Data& in, ee2::TestAllRequiredTypesProto2_Data& out, bool& ok);
void Encode(const w2::TestAllRequiredTypesProto2_NestedMessage& in, e2::TestAllRequiredTypesProto2_NestedMessage& out, bool& ok);
void Encode(const we2::TestAllRequiredTypesProto2_NestedMessage& in, ee2::TestAllRequiredTypesProto2_NestedMessage& out, bool& ok);
void Encode(const w2::TestAllTypesProto2& in, e2::TestAllTypesProto2& out, bool& ok);
void Encode(const we2::TestAllTypesProto2& in, ee2::TestAllTypesProto2& out, bool& ok);
void Encode(const w2::TestAllTypesProto2_Data& in, e2::TestAllTypesProto2_Data& out, bool& ok);
void Encode(const we2::TestAllTypesProto2_Data& in, ee2::TestAllTypesProto2_Data& out, bool& ok);
void Encode(const w2::TestAllTypesProto2_MessageSetCorrect& in, e2::TestAllTypesProto2_MessageSetCorrect& out, bool& ok);
void Encode(const we2::TestAllTypesProto2_MessageSetCorrect& in, ee2::TestAllTypesProto2_MessageSetCorrect& out, bool& ok);
void Encode(const w2::TestAllTypesProto2_MultiWordGroupField& in, e2::TestAllTypesProto2_MultiWordGroupField& out, bool& ok);
void Encode(const we2::TestAllTypesProto2_MultiWordGroupField& in, ee2::TestAllTypesProto2_MultiWordGroupField& out, bool& ok);
void Encode(const w2::TestAllTypesProto2_NestedMessage& in, e2::TestAllTypesProto2_NestedMessage& out, bool& ok);
void Encode(const we2::TestAllTypesProto2_NestedMessage& in, ee2::TestAllTypesProto2_NestedMessage& out, bool& ok);
void Encode(const w3::ForeignMessage& in, e3::ForeignMessage& out, bool& ok);
void Encode(const we3::ForeignMessage& in, ee3::ForeignMessage& out, bool& ok);
void Encode(const w3::TestAllTypesProto3& in, e3::TestAllTypesProto3& out, bool& ok);
void Encode(const we3::TestAllTypesProto3& in, ee3::TestAllTypesProto3& out, bool& ok);
void Encode(const w3::TestAllTypesProto3_NestedMessage& in, e3::TestAllTypesProto3_NestedMessage& out, bool& ok);
void Encode(const we3::TestAllTypesProto3_NestedMessage& in, ee3::TestAllTypesProto3_NestedMessage& out, bool& ok);
void Encode(const wk::Any& in, ek::Any& out, bool& ok);
void Encode(const wk::Duration& in, ek::Duration& out, bool& ok);
void Encode(const wk::Empty& in, ek::Empty& out, bool& ok);
void Encode(const wk::FieldMask& in, ek::FieldMask& out, bool& ok);
void Encode(const wk::ListValue& in, ek::ListValue& out, bool& ok);
void Encode(const wk::Struct& in, ek::Struct& out, bool& ok);
void Encode(const wk::Value& in, ek::Value& out, bool& ok);
void Encode(const wk::Timestamp& in, ek::Timestamp& out, bool& ok);
void Encode(const wk::BoolValue& in, ek::BoolValue& out, bool& ok);
void Encode(const wk::BytesValue& in, ek::BytesValue& out, bool& ok);
void Encode(const wk::DoubleValue& in, ek::DoubleValue& out, bool& ok);
void Encode(const wk::FloatValue& in, ek::FloatValue& out, bool& ok);
void Encode(const wk::Int32Value& in, ek::Int32Value& out, bool& ok);
void Encode(const wk::Int64Value& in, ek::Int64Value& out, bool& ok);
void Encode(const wk::StringValue& in, ek::StringValue& out, bool& ok);
void Encode(const wk::UInt32Value& in, ek::UInt32Value& out, bool& ok);
void Encode(const wk::UInt64Value& in, ek::UInt64Value& out, bool& ok);

// Decodes every occurrence of a singular message field, in wire order, and
// calls `emit` with each.
template <class M, class Emit>
void ForEachDecoded(const wolaz::lazy<M>& in, bool& ok, const Emit& emit) {
  in.for_each_occurrence([&](wolaz::string_view body) {
    const wolaz::expected<M> decoded =
        wolaz::internal_decode<M>(body, in.depth());
    if (!decoded) {
      ok = false;
    } else {
      emit(*decoded);
    }
    return ok;
  });
}

// One field each. They name the decoded field and the encoder method, which
// are the same, since both come from the field's name.
#define ENC(f) \
  if (in.f) out.f(*in.f);
#define ENC_MSG(f)                                                \
  if (in.f) {                                                     \
    ForEachDecoded(in.f, ok, [&](const auto& m) {                 \
      out.f([&](auto& sub) { Encode(m, sub, ok); });              \
    });                                                           \
  }
#define ENC_REP(f) out.f(in.f);
#define ENC_REP_MSG(f)                                            \
  for (const auto& e : in.f) {                                    \
    const auto m = e.get();                                       \
    if (!m) {                                                     \
      ok = false;                                                 \
      break;                                                      \
    }                                                             \
    out.f##_add([&](auto& sub) { Encode(*m, sub, ok); });         \
  }
// A map entry, key and value both written, defaults included, as stock
// protobuf writes them.
#define ENC_MAP(f)                                                        \
  for (const auto& e : in.f) {                                            \
    const auto entry = e.get();                                           \
    if (!entry) {                                                         \
      ok = false;                                                         \
      break;                                                              \
    }                                                                     \
    using K = std::decay_t<decltype(*entry->key)>;                        \
    using V = std::decay_t<decltype(*entry->value)>;                      \
    out.f##_put(entry->key.value_or(K{}), entry->value.value_or(V{}));    \
  }
#define ENC_MAP_MSG(f)                                                    \
  for (const auto& e : in.f) {                                            \
    const auto entry = e.get();                                           \
    if (!entry) {                                                         \
      ok = false;                                                         \
      break;                                                              \
    }                                                                     \
    using K = std::decay_t<decltype(*entry->key)>;                        \
    out.f##_put(entry->key.value_or(K{}), [&](auto& sub) {                \
      if (entry->value) {                                                 \
        const auto value = entry->value.get();                            \
        if (!value) {                                                     \
          ok = false;                                                     \
        } else {                                                          \
          Encode(*value, sub, ok);                                        \
        }                                                                 \
      }                                                                   \
    });                                                                   \
  }
// A oneof member: only the one that won on the wire.
#define ENC_ONEOF(oneof, f) \
  if (in.oneof##_case == W::oneof::f) out.f(*in.f);
#define ENC_ONEOF_MSG(oneof, f) \
  if (in.oneof##_case == W::oneof::f) ENC_MSG(f)

template <class W, class E>
void EncodeForeignMessageEdition2023(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(c)
}

template <class W, class E>
void EncodeTestAllTypesEdition2023(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(optional_int32)
  ENC(optional_int64)
  ENC(optional_uint32)
  ENC(optional_uint64)
  ENC(optional_sint32)
  ENC(optional_sint64)
  ENC(optional_fixed32)
  ENC(optional_fixed64)
  ENC(optional_sfixed32)
  ENC(optional_sfixed64)
  ENC(optional_float)
  ENC(optional_double)
  ENC(optional_bool)
  ENC(optional_string)
  ENC(optional_bytes)
  ENC_MSG(optional_nested_message)
  ENC_MSG(optional_foreign_message)
  ENC(optional_nested_enum)
  ENC(optional_foreign_enum)
  ENC(optional_string_piece)
  ENC(optional_cord)
  ENC_MSG(recursive_message)
  ENC_REP(repeated_int32)
  ENC_REP(repeated_int64)
  ENC_REP(repeated_uint32)
  ENC_REP(repeated_uint64)
  ENC_REP(repeated_sint32)
  ENC_REP(repeated_sint64)
  ENC_REP(repeated_fixed32)
  ENC_REP(repeated_fixed64)
  ENC_REP(repeated_sfixed32)
  ENC_REP(repeated_sfixed64)
  ENC_REP(repeated_float)
  ENC_REP(repeated_double)
  ENC_REP(repeated_bool)
  ENC_REP(repeated_string)
  ENC_REP(repeated_bytes)
  ENC_REP_MSG(repeated_nested_message)
  ENC_REP_MSG(repeated_foreign_message)
  ENC_REP(repeated_nested_enum)
  ENC_REP(repeated_foreign_enum)
  ENC_REP(repeated_string_piece)
  ENC_REP(repeated_cord)
  ENC_MAP(map_int32_int32)
  ENC_MAP(map_int64_int64)
  ENC_MAP(map_uint32_uint32)
  ENC_MAP(map_uint64_uint64)
  ENC_MAP(map_sint32_sint32)
  ENC_MAP(map_sint64_sint64)
  ENC_MAP(map_fixed32_fixed32)
  ENC_MAP(map_fixed64_fixed64)
  ENC_MAP(map_sfixed32_sfixed32)
  ENC_MAP(map_sfixed64_sfixed64)
  ENC_MAP(map_int32_float)
  ENC_MAP(map_int32_double)
  ENC_MAP(map_bool_bool)
  ENC_MAP(map_string_string)
  ENC_MAP(map_string_bytes)
  ENC_MAP_MSG(map_string_nested_message)
  ENC_MAP_MSG(map_string_foreign_message)
  ENC_MAP(map_string_nested_enum)
  ENC_MAP(map_string_foreign_enum)
  ENC_REP(packed_int32)
  ENC_REP(packed_int64)
  ENC_REP(packed_uint32)
  ENC_REP(packed_uint64)
  ENC_REP(packed_sint32)
  ENC_REP(packed_sint64)
  ENC_REP(packed_fixed32)
  ENC_REP(packed_fixed64)
  ENC_REP(packed_sfixed32)
  ENC_REP(packed_sfixed64)
  ENC_REP(packed_float)
  ENC_REP(packed_double)
  ENC_REP(packed_bool)
  ENC_REP(packed_nested_enum)
  ENC_REP(unpacked_int32)
  ENC_REP(unpacked_int64)
  ENC_REP(unpacked_uint32)
  ENC_REP(unpacked_uint64)
  ENC_REP(unpacked_sint32)
  ENC_REP(unpacked_sint64)
  ENC_REP(unpacked_fixed32)
  ENC_REP(unpacked_fixed64)
  ENC_REP(unpacked_sfixed32)
  ENC_REP(unpacked_sfixed64)
  ENC_REP(unpacked_float)
  ENC_REP(unpacked_double)
  ENC_REP(unpacked_bool)
  ENC_REP(unpacked_nested_enum)
  ENC_ONEOF(oneof_field, oneof_uint32)
  ENC_ONEOF_MSG(oneof_field, oneof_nested_message)
  ENC_ONEOF(oneof_field, oneof_string)
  ENC_ONEOF(oneof_field, oneof_bytes)
  ENC_ONEOF(oneof_field, oneof_bool)
  ENC_ONEOF(oneof_field, oneof_uint64)
  ENC_ONEOF(oneof_field, oneof_float)
  ENC_ONEOF(oneof_field, oneof_double)
  ENC_ONEOF(oneof_field, oneof_enum)
  ENC_MSG(groupliketype)
  ENC_MSG(delimited_field)
  ENC_MAP_MSG(map_recursive)
}

template <class W, class E>
void EncodeTestAllTypesEdition2023_GroupLikeType(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(group_int32)
  ENC(group_uint32)
}

template <class W, class E>
void EncodeTestAllTypesEdition2023_NestedMessage(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(a)
  ENC_MSG(corecursive)
}

template <class W, class E>
void EncodeForeignMessageProto2(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(c)
}

template <class W, class E>
void EncodeTestAllRequiredTypesProto2(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(required_int32)
  ENC(required_int64)
  ENC(required_uint32)
  ENC(required_uint64)
  ENC(required_sint32)
  ENC(required_sint64)
  ENC(required_fixed32)
  ENC(required_fixed64)
  ENC(required_sfixed32)
  ENC(required_sfixed64)
  ENC(required_float)
  ENC(required_double)
  ENC(required_bool)
  ENC(required_string)
  ENC(required_bytes)
  ENC_MSG(required_nested_message)
  ENC_MSG(required_foreign_message)
  ENC(required_nested_enum)
  ENC(required_foreign_enum)
  ENC(required_string_piece)
  ENC(required_cord)
  ENC_MSG(recursive_message)
  ENC_MSG(optional_recursive_message)
  ENC_MSG(data)
  ENC(default_int32)
  ENC(default_int64)
  ENC(default_uint32)
  ENC(default_uint64)
  ENC(default_sint32)
  ENC(default_sint64)
  ENC(default_fixed32)
  ENC(default_fixed64)
  ENC(default_sfixed32)
  ENC(default_sfixed64)
  ENC(default_float)
  ENC(default_double)
  ENC(default_bool)
  ENC(default_string)
  ENC(default_bytes)
}

template <class W, class E>
void EncodeTestAllRequiredTypesProto2_Data(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(group_int32)
  ENC(group_uint32)
}

template <class W, class E>
void EncodeTestAllRequiredTypesProto2_NestedMessage(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(a)
  ENC_MSG(corecursive)
  ENC_MSG(optional_corecursive)
}

template <class W, class E>
void EncodeTestAllTypesProto2(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(optional_int32)
  ENC(optional_int64)
  ENC(optional_uint32)
  ENC(optional_uint64)
  ENC(optional_sint32)
  ENC(optional_sint64)
  ENC(optional_fixed32)
  ENC(optional_fixed64)
  ENC(optional_sfixed32)
  ENC(optional_sfixed64)
  ENC(optional_float)
  ENC(optional_double)
  ENC(optional_bool)
  ENC(optional_string)
  ENC(optional_bytes)
  ENC_MSG(optional_nested_message)
  ENC_MSG(optional_foreign_message)
  ENC(optional_nested_enum)
  ENC(optional_foreign_enum)
  ENC(optional_string_piece)
  ENC(optional_cord)
  ENC_MSG(recursive_message)
  ENC_REP(repeated_int32)
  ENC_REP(repeated_int64)
  ENC_REP(repeated_uint32)
  ENC_REP(repeated_uint64)
  ENC_REP(repeated_sint32)
  ENC_REP(repeated_sint64)
  ENC_REP(repeated_fixed32)
  ENC_REP(repeated_fixed64)
  ENC_REP(repeated_sfixed32)
  ENC_REP(repeated_sfixed64)
  ENC_REP(repeated_float)
  ENC_REP(repeated_double)
  ENC_REP(repeated_bool)
  ENC_REP(repeated_string)
  ENC_REP(repeated_bytes)
  ENC_REP_MSG(repeated_nested_message)
  ENC_REP_MSG(repeated_foreign_message)
  ENC_REP(repeated_nested_enum)
  ENC_REP(repeated_foreign_enum)
  ENC_REP(repeated_string_piece)
  ENC_REP(repeated_cord)
  ENC_MAP(map_int32_int32)
  ENC_MAP(map_int64_int64)
  ENC_MAP(map_uint32_uint32)
  ENC_MAP(map_uint64_uint64)
  ENC_MAP(map_sint32_sint32)
  ENC_MAP(map_sint64_sint64)
  ENC_MAP(map_fixed32_fixed32)
  ENC_MAP(map_fixed64_fixed64)
  ENC_MAP(map_sfixed32_sfixed32)
  ENC_MAP(map_sfixed64_sfixed64)
  ENC_MAP(map_int32_float)
  ENC_MAP(map_int32_double)
  ENC_MAP(map_bool_bool)
  ENC_MAP(map_string_string)
  ENC_MAP(map_string_bytes)
  ENC_MAP_MSG(map_string_nested_message)
  ENC_MAP_MSG(map_string_foreign_message)
  ENC_MAP(map_string_nested_enum)
  ENC_MAP(map_string_foreign_enum)
  ENC_REP(packed_int32)
  ENC_REP(packed_int64)
  ENC_REP(packed_uint32)
  ENC_REP(packed_uint64)
  ENC_REP(packed_sint32)
  ENC_REP(packed_sint64)
  ENC_REP(packed_fixed32)
  ENC_REP(packed_fixed64)
  ENC_REP(packed_sfixed32)
  ENC_REP(packed_sfixed64)
  ENC_REP(packed_float)
  ENC_REP(packed_double)
  ENC_REP(packed_bool)
  ENC_REP(packed_nested_enum)
  ENC_REP(unpacked_int32)
  ENC_REP(unpacked_int64)
  ENC_REP(unpacked_uint32)
  ENC_REP(unpacked_uint64)
  ENC_REP(unpacked_sint32)
  ENC_REP(unpacked_sint64)
  ENC_REP(unpacked_fixed32)
  ENC_REP(unpacked_fixed64)
  ENC_REP(unpacked_sfixed32)
  ENC_REP(unpacked_sfixed64)
  ENC_REP(unpacked_float)
  ENC_REP(unpacked_double)
  ENC_REP(unpacked_bool)
  ENC_REP(unpacked_nested_enum)
  ENC_MAP_MSG(map_int32_nested_message)
  ENC_MAP(map_int32_bool)
  ENC_ONEOF(oneof_field, oneof_uint32)
  ENC_ONEOF_MSG(oneof_field, oneof_nested_message)
  ENC_ONEOF(oneof_field, oneof_string)
  ENC_ONEOF(oneof_field, oneof_bytes)
  ENC_ONEOF(oneof_field, oneof_bool)
  ENC_ONEOF(oneof_field, oneof_uint64)
  ENC_ONEOF(oneof_field, oneof_float)
  ENC_ONEOF(oneof_field, oneof_double)
  ENC_ONEOF(oneof_field, oneof_enum)
  ENC_MSG(data)
  ENC_MSG(multiwordgroupfield)
  ENC(default_int32)
  ENC(default_int64)
  ENC(default_uint32)
  ENC(default_uint64)
  ENC(default_sint32)
  ENC(default_sint64)
  ENC(default_fixed32)
  ENC(default_fixed64)
  ENC(default_sfixed32)
  ENC(default_sfixed64)
  ENC(default_float)
  ENC(default_double)
  ENC(default_bool)
  ENC(default_string)
  ENC(default_bytes)
  ENC(fieldname1)
  ENC(field_name2)
  ENC(field_name3)
  ENC(field_name4_)
  ENC(field0name5)
  ENC(field_0_name6)
  ENC(fieldName7)
  ENC(FieldName8)
  ENC(field_Name9)
  ENC(Field_Name10)
  ENC(FIELD_NAME11)
  ENC(FIELD_name12)
  ENC(field_name13)
  ENC(Field_name14)
  ENC(field_name15)
  ENC(field_Name16)
  ENC(field_name17_)
  ENC(Field_name18_)
  ENC_MSG(message_set_correct)
}

template <class W, class E>
void EncodeTestAllTypesProto2_Data(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(group_int32)
  ENC(group_uint32)
}

template <class W, class E>
void EncodeTestAllTypesProto2_MessageSetCorrect(const W& in, E& out, bool& ok) {
  static_cast<void>(in);
  static_cast<void>(out);
  static_cast<void>(ok);
}

template <class W, class E>
void EncodeTestAllTypesProto2_MultiWordGroupField(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(group_int32)
  ENC(group_uint32)
}

template <class W, class E>
void EncodeTestAllTypesProto2_NestedMessage(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(a)
  ENC_MSG(corecursive)
}

template <class W, class E>
void EncodeForeignMessage(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(c)
}

template <class W, class E>
void EncodeTestAllTypesProto3(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(optional_int32)
  ENC(optional_int64)
  ENC(optional_uint32)
  ENC(optional_uint64)
  ENC(optional_sint32)
  ENC(optional_sint64)
  ENC(optional_fixed32)
  ENC(optional_fixed64)
  ENC(optional_sfixed32)
  ENC(optional_sfixed64)
  ENC(optional_float)
  ENC(optional_double)
  ENC(optional_bool)
  ENC(optional_string)
  ENC(optional_bytes)
  ENC_MSG(optional_nested_message)
  ENC_MSG(optional_foreign_message)
  ENC(optional_nested_enum)
  ENC(optional_foreign_enum)
  ENC(optional_aliased_enum)
  ENC(optional_string_piece)
  ENC(optional_cord)
  ENC_MSG(recursive_message)
  ENC_REP(repeated_int32)
  ENC_REP(repeated_int64)
  ENC_REP(repeated_uint32)
  ENC_REP(repeated_uint64)
  ENC_REP(repeated_sint32)
  ENC_REP(repeated_sint64)
  ENC_REP(repeated_fixed32)
  ENC_REP(repeated_fixed64)
  ENC_REP(repeated_sfixed32)
  ENC_REP(repeated_sfixed64)
  ENC_REP(repeated_float)
  ENC_REP(repeated_double)
  ENC_REP(repeated_bool)
  ENC_REP(repeated_string)
  ENC_REP(repeated_bytes)
  ENC_REP_MSG(repeated_nested_message)
  ENC_REP_MSG(repeated_foreign_message)
  ENC_REP(repeated_nested_enum)
  ENC_REP(repeated_foreign_enum)
  ENC_REP(repeated_string_piece)
  ENC_REP(repeated_cord)
  ENC_MAP(map_int32_int32)
  ENC_MAP(map_int64_int64)
  ENC_MAP(map_uint32_uint32)
  ENC_MAP(map_uint64_uint64)
  ENC_MAP(map_sint32_sint32)
  ENC_MAP(map_sint64_sint64)
  ENC_MAP(map_fixed32_fixed32)
  ENC_MAP(map_fixed64_fixed64)
  ENC_MAP(map_sfixed32_sfixed32)
  ENC_MAP(map_sfixed64_sfixed64)
  ENC_MAP(map_int32_float)
  ENC_MAP(map_int32_double)
  ENC_MAP(map_bool_bool)
  ENC_MAP(map_string_string)
  ENC_MAP(map_string_bytes)
  ENC_MAP_MSG(map_string_nested_message)
  ENC_MAP_MSG(map_string_foreign_message)
  ENC_MAP(map_string_nested_enum)
  ENC_MAP(map_string_foreign_enum)
  ENC_REP(packed_int32)
  ENC_REP(packed_int64)
  ENC_REP(packed_uint32)
  ENC_REP(packed_uint64)
  ENC_REP(packed_sint32)
  ENC_REP(packed_sint64)
  ENC_REP(packed_fixed32)
  ENC_REP(packed_fixed64)
  ENC_REP(packed_sfixed32)
  ENC_REP(packed_sfixed64)
  ENC_REP(packed_float)
  ENC_REP(packed_double)
  ENC_REP(packed_bool)
  ENC_REP(packed_nested_enum)
  ENC_REP(unpacked_int32)
  ENC_REP(unpacked_int64)
  ENC_REP(unpacked_uint32)
  ENC_REP(unpacked_uint64)
  ENC_REP(unpacked_sint32)
  ENC_REP(unpacked_sint64)
  ENC_REP(unpacked_fixed32)
  ENC_REP(unpacked_fixed64)
  ENC_REP(unpacked_sfixed32)
  ENC_REP(unpacked_sfixed64)
  ENC_REP(unpacked_float)
  ENC_REP(unpacked_double)
  ENC_REP(unpacked_bool)
  ENC_REP(unpacked_nested_enum)
  ENC_ONEOF(oneof_field, oneof_uint32)
  ENC_ONEOF_MSG(oneof_field, oneof_nested_message)
  ENC_ONEOF(oneof_field, oneof_string)
  ENC_ONEOF(oneof_field, oneof_bytes)
  ENC_ONEOF(oneof_field, oneof_bool)
  ENC_ONEOF(oneof_field, oneof_uint64)
  ENC_ONEOF(oneof_field, oneof_float)
  ENC_ONEOF(oneof_field, oneof_double)
  ENC_ONEOF(oneof_field, oneof_enum)
  ENC_ONEOF(oneof_field, oneof_null_value)
  ENC_MSG(optional_bool_wrapper)
  ENC_MSG(optional_int32_wrapper)
  ENC_MSG(optional_int64_wrapper)
  ENC_MSG(optional_uint32_wrapper)
  ENC_MSG(optional_uint64_wrapper)
  ENC_MSG(optional_float_wrapper)
  ENC_MSG(optional_double_wrapper)
  ENC_MSG(optional_string_wrapper)
  ENC_MSG(optional_bytes_wrapper)
  ENC_REP_MSG(repeated_bool_wrapper)
  ENC_REP_MSG(repeated_int32_wrapper)
  ENC_REP_MSG(repeated_int64_wrapper)
  ENC_REP_MSG(repeated_uint32_wrapper)
  ENC_REP_MSG(repeated_uint64_wrapper)
  ENC_REP_MSG(repeated_float_wrapper)
  ENC_REP_MSG(repeated_double_wrapper)
  ENC_REP_MSG(repeated_string_wrapper)
  ENC_REP_MSG(repeated_bytes_wrapper)
  ENC_MSG(optional_duration)
  ENC_MSG(optional_timestamp)
  ENC_MSG(optional_field_mask)
  ENC_MSG(optional_struct)
  ENC_MSG(optional_any)
  ENC_MSG(optional_value)
  ENC(optional_null_value)
  ENC_MSG(optional_empty)
  ENC_REP_MSG(repeated_duration)
  ENC_REP_MSG(repeated_timestamp)
  ENC_REP_MSG(repeated_fieldmask)
  ENC_REP_MSG(repeated_any)
  ENC_REP_MSG(repeated_value)
  ENC_REP_MSG(repeated_list_value)
  ENC_REP_MSG(repeated_empty)
  ENC_REP_MSG(repeated_struct)
  ENC(fieldname1)
  ENC(field_name2)
  ENC(field_name3)
  ENC(field_name4_)
  ENC(field0name5)
  ENC(field_0_name6)
  ENC(fieldName7)
  ENC(FieldName8)
  ENC(field_Name9)
  ENC(Field_Name10)
  ENC(FIELD_NAME11)
  ENC(FIELD_name12)
  ENC(field_name13)
  ENC(Field_name14)
  ENC(field_name15)
  ENC(field_Name16)
  ENC(field_name17_)
  ENC(Field_name18_)
}

template <class W, class E>
void EncodeTestAllTypesProto3_NestedMessage(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(a)
  ENC_MSG(corecursive)
}

template <class W, class E>
void EncodeAny(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(type_url)
  ENC(value)
}

template <class W, class E>
void EncodeDuration(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(seconds)
  ENC(nanos)
}

template <class W, class E>
void EncodeEmpty(const W& in, E& out, bool& ok) {
  static_cast<void>(in);
  static_cast<void>(out);
  static_cast<void>(ok);
}

template <class W, class E>
void EncodeFieldMask(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC_REP(paths)
}

template <class W, class E>
void EncodeListValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC_REP_MSG(values)
}

template <class W, class E>
void EncodeStruct(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC_MAP_MSG(fields)
}

template <class W, class E>
void EncodeValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC_ONEOF(kind, null_value)
  ENC_ONEOF(kind, number_value)
  ENC_ONEOF(kind, string_value)
  ENC_ONEOF(kind, bool_value)
  ENC_ONEOF_MSG(kind, struct_value)
  ENC_ONEOF_MSG(kind, list_value)
}

template <class W, class E>
void EncodeTimestamp(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(seconds)
  ENC(nanos)
}

template <class W, class E>
void EncodeBoolValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeBytesValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeDoubleValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeFloatValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeInt32Value(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeInt64Value(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeStringValue(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeUInt32Value(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

template <class W, class E>
void EncodeUInt64Value(const W& in, E& out, bool& ok) {
  static_cast<void>(ok);  // used only by messages with submessages
  ENC(value)
}

#undef ENC
#undef ENC_MSG
#undef ENC_REP
#undef ENC_REP_MSG
#undef ENC_MAP
#undef ENC_MAP_MSG
#undef ENC_ONEOF
#undef ENC_ONEOF_MSG

void Encode(const wed::ForeignMessageEdition2023& in, eed::ForeignMessageEdition2023& out, bool& ok) {
  EncodeForeignMessageEdition2023(in, out, ok);
}

void Encode(const wed::TestAllTypesEdition2023& in, eed::TestAllTypesEdition2023& out, bool& ok) {
  EncodeTestAllTypesEdition2023(in, out, ok);
}

void Encode(const wed::TestAllTypesEdition2023_GroupLikeType& in, eed::TestAllTypesEdition2023_GroupLikeType& out, bool& ok) {
  EncodeTestAllTypesEdition2023_GroupLikeType(in, out, ok);
}

void Encode(const wed::TestAllTypesEdition2023_NestedMessage& in, eed::TestAllTypesEdition2023_NestedMessage& out, bool& ok) {
  EncodeTestAllTypesEdition2023_NestedMessage(in, out, ok);
}

void Encode(const w2::ForeignMessageProto2& in, e2::ForeignMessageProto2& out, bool& ok) {
  EncodeForeignMessageProto2(in, out, ok);
}

void Encode(const we2::ForeignMessageProto2& in, ee2::ForeignMessageProto2& out, bool& ok) {
  EncodeForeignMessageProto2(in, out, ok);
}

void Encode(const w2::TestAllRequiredTypesProto2& in, e2::TestAllRequiredTypesProto2& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2(in, out, ok);
}

void Encode(const we2::TestAllRequiredTypesProto2& in, ee2::TestAllRequiredTypesProto2& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2(in, out, ok);
}

void Encode(const w2::TestAllRequiredTypesProto2_Data& in, e2::TestAllRequiredTypesProto2_Data& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2_Data(in, out, ok);
}

void Encode(const we2::TestAllRequiredTypesProto2_Data& in, ee2::TestAllRequiredTypesProto2_Data& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2_Data(in, out, ok);
}

void Encode(const w2::TestAllRequiredTypesProto2_NestedMessage& in, e2::TestAllRequiredTypesProto2_NestedMessage& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2_NestedMessage(in, out, ok);
}

void Encode(const we2::TestAllRequiredTypesProto2_NestedMessage& in, ee2::TestAllRequiredTypesProto2_NestedMessage& out, bool& ok) {
  EncodeTestAllRequiredTypesProto2_NestedMessage(in, out, ok);
}

void Encode(const w2::TestAllTypesProto2& in, e2::TestAllTypesProto2& out, bool& ok) {
  EncodeTestAllTypesProto2(in, out, ok);
}

void Encode(const we2::TestAllTypesProto2& in, ee2::TestAllTypesProto2& out, bool& ok) {
  EncodeTestAllTypesProto2(in, out, ok);
}

void Encode(const w2::TestAllTypesProto2_Data& in, e2::TestAllTypesProto2_Data& out, bool& ok) {
  EncodeTestAllTypesProto2_Data(in, out, ok);
}

void Encode(const we2::TestAllTypesProto2_Data& in, ee2::TestAllTypesProto2_Data& out, bool& ok) {
  EncodeTestAllTypesProto2_Data(in, out, ok);
}

void Encode(const w2::TestAllTypesProto2_MessageSetCorrect& in, e2::TestAllTypesProto2_MessageSetCorrect& out, bool& ok) {
  EncodeTestAllTypesProto2_MessageSetCorrect(in, out, ok);
}

void Encode(const we2::TestAllTypesProto2_MessageSetCorrect& in, ee2::TestAllTypesProto2_MessageSetCorrect& out, bool& ok) {
  EncodeTestAllTypesProto2_MessageSetCorrect(in, out, ok);
}

void Encode(const w2::TestAllTypesProto2_MultiWordGroupField& in, e2::TestAllTypesProto2_MultiWordGroupField& out, bool& ok) {
  EncodeTestAllTypesProto2_MultiWordGroupField(in, out, ok);
}

void Encode(const we2::TestAllTypesProto2_MultiWordGroupField& in, ee2::TestAllTypesProto2_MultiWordGroupField& out, bool& ok) {
  EncodeTestAllTypesProto2_MultiWordGroupField(in, out, ok);
}

void Encode(const w2::TestAllTypesProto2_NestedMessage& in, e2::TestAllTypesProto2_NestedMessage& out, bool& ok) {
  EncodeTestAllTypesProto2_NestedMessage(in, out, ok);
}

void Encode(const we2::TestAllTypesProto2_NestedMessage& in, ee2::TestAllTypesProto2_NestedMessage& out, bool& ok) {
  EncodeTestAllTypesProto2_NestedMessage(in, out, ok);
}

void Encode(const w3::ForeignMessage& in, e3::ForeignMessage& out, bool& ok) {
  EncodeForeignMessage(in, out, ok);
}

void Encode(const we3::ForeignMessage& in, ee3::ForeignMessage& out, bool& ok) {
  EncodeForeignMessage(in, out, ok);
}

void Encode(const w3::TestAllTypesProto3& in, e3::TestAllTypesProto3& out, bool& ok) {
  EncodeTestAllTypesProto3(in, out, ok);
}

void Encode(const we3::TestAllTypesProto3& in, ee3::TestAllTypesProto3& out, bool& ok) {
  EncodeTestAllTypesProto3(in, out, ok);
}

void Encode(const w3::TestAllTypesProto3_NestedMessage& in, e3::TestAllTypesProto3_NestedMessage& out, bool& ok) {
  EncodeTestAllTypesProto3_NestedMessage(in, out, ok);
}

void Encode(const we3::TestAllTypesProto3_NestedMessage& in, ee3::TestAllTypesProto3_NestedMessage& out, bool& ok) {
  EncodeTestAllTypesProto3_NestedMessage(in, out, ok);
}

void Encode(const wk::Any& in, ek::Any& out, bool& ok) {
  EncodeAny(in, out, ok);
}

void Encode(const wk::Duration& in, ek::Duration& out, bool& ok) {
  EncodeDuration(in, out, ok);
}

void Encode(const wk::Empty& in, ek::Empty& out, bool& ok) {
  EncodeEmpty(in, out, ok);
}

void Encode(const wk::FieldMask& in, ek::FieldMask& out, bool& ok) {
  EncodeFieldMask(in, out, ok);
}

void Encode(const wk::ListValue& in, ek::ListValue& out, bool& ok) {
  EncodeListValue(in, out, ok);
}

void Encode(const wk::Struct& in, ek::Struct& out, bool& ok) {
  EncodeStruct(in, out, ok);
}

void Encode(const wk::Value& in, ek::Value& out, bool& ok) {
  EncodeValue(in, out, ok);
}

void Encode(const wk::Timestamp& in, ek::Timestamp& out, bool& ok) {
  EncodeTimestamp(in, out, ok);
}

void Encode(const wk::BoolValue& in, ek::BoolValue& out, bool& ok) {
  EncodeBoolValue(in, out, ok);
}

void Encode(const wk::BytesValue& in, ek::BytesValue& out, bool& ok) {
  EncodeBytesValue(in, out, ok);
}

void Encode(const wk::DoubleValue& in, ek::DoubleValue& out, bool& ok) {
  EncodeDoubleValue(in, out, ok);
}

void Encode(const wk::FloatValue& in, ek::FloatValue& out, bool& ok) {
  EncodeFloatValue(in, out, ok);
}

void Encode(const wk::Int32Value& in, ek::Int32Value& out, bool& ok) {
  EncodeInt32Value(in, out, ok);
}

void Encode(const wk::Int64Value& in, ek::Int64Value& out, bool& ok) {
  EncodeInt64Value(in, out, ok);
}

void Encode(const wk::StringValue& in, ek::StringValue& out, bool& ok) {
  EncodeStringValue(in, out, ok);
}

void Encode(const wk::UInt32Value& in, ek::UInt32Value& out, bool& ok) {
  EncodeUInt32Value(in, out, ok);
}

void Encode(const wk::UInt64Value& in, ek::UInt64Value& out, bool& ok) {
  EncodeUInt64Value(in, out, ok);
}

// Required fields ------------------------------------------------------------
//
// Stock parsing rejects a TestAllRequiredTypesProto2 with a required field
// unset, anywhere in the message: in a submessage that is required, or that
// is optional but present. wolaz does not enforce `required`, so the check is
// here.

template <class M>
bool Initialized(const wolaz::lazy<M>& in, bool required);

template <class N>
bool NestedInitialized(const N& in);

// TestAllRequiredTypesProto2 (and its editions copy).
template <class W>
bool RequiredInitialized(const W& in) {
  return in.required_int32 && in.required_int64 && in.required_uint32 &&
         in.required_uint64 && in.required_sint32 && in.required_sint64 &&
         in.required_fixed32 && in.required_fixed64 &&
         in.required_sfixed32 && in.required_sfixed64 &&
         in.required_float && in.required_double && in.required_bool &&
         in.required_string && in.required_bytes &&
         in.required_nested_enum && in.required_foreign_enum &&
         in.required_string_piece && in.required_cord &&
         in.default_int32 && in.default_int64 && in.default_uint32 &&
         in.default_uint64 && in.default_sint32 && in.default_sint64 &&
         in.default_fixed32 && in.default_fixed64 && in.default_sfixed32 &&
         in.default_sfixed64 && in.default_float && in.default_double &&
         in.default_bool && in.default_string && in.default_bytes &&
         Initialized(in.required_nested_message, true) &&
         Initialized(in.required_foreign_message, true) &&
         Initialized(in.recursive_message, true) &&
         Initialized(in.optional_recursive_message, false) &&
         Initialized(in.data, true);
}

// The other messages TestAllRequiredTypesProto2 holds.
template <class N>
bool NestedInitialized(const N& in) {
  return in.a && Initialized(in.corecursive, true) &&
         Initialized(in.optional_corecursive, false);
}
bool NestedInitialized(const w2::ForeignMessageProto2&) { return true; }
bool NestedInitialized(const we2::ForeignMessageProto2&) { return true; }
bool NestedInitialized(const w2::TestAllRequiredTypesProto2_Data& in) {
  return in.group_int32 && in.group_uint32;
}
bool NestedInitialized(const we2::TestAllRequiredTypesProto2_Data& in) {
  return in.group_int32 && in.group_uint32;
}
bool NestedInitialized(const w2::TestAllRequiredTypesProto2& in) {
  return RequiredInitialized(in);
}
bool NestedInitialized(const we2::TestAllRequiredTypesProto2& in) {
  return RequiredInitialized(in);
}

// A submessage field: initialized if absent and not required, or present and
// itself initialized.
template <class M>
bool Initialized(const wolaz::lazy<M>& in, bool required) {
  if (!in) return !required;
  const wolaz::expected<M> m = in.get();
  return m && NestedInitialized(*m);
}

// The protocol ---------------------------------------------------------------

// Reads exactly `size` bytes from stdin. Returns false on clean EOF.
bool ReadExactly(void* out, std::size_t size) {
  char* p = static_cast<char*>(out);
  std::size_t got = 0;
  while (got < size) {
    const std::size_t n = std::fread(p + got, 1, size - got, stdin);
    if (n == 0) return false;
    got += n;
  }
  return true;
}

void WriteExactly(const void* data, std::size_t size) {
  const char* p = static_cast<const char*>(data);
  std::size_t put = 0;
  while (put < size) {
    const std::size_t n = std::fwrite(p + put, 1, size - put, stdout);
    if (n == 0) {
      std::fprintf(stderr, "wolaz_encode_conformer: short write to stdout\n");
      std::exit(1);
    }
    put += n;
  }
}

// Decodes `payload` as `W` with wolaz, and encodes it again with encoder `E`.
template <class W, class E>
void DecodeAndReencode(const std::string& payload,
                       ConformanceResponse* response) {
  const wolaz::expected<W> decoded =
      wolaz::decode<W>(std::string_view(payload));
  if (!decoded) {
    response->set_parse_error(std::string(decoded.error()));
    return;
  }
  if constexpr (std::is_same_v<W, w2::TestAllRequiredTypesProto2> ||
                std::is_same_v<W, we2::TestAllRequiredTypesProto2>) {
    if (!RequiredInitialized(*decoded)) {
      response->set_parse_error("required field missing");
      return;
    }
  }

  // One context per message type for the whole run, so that LEN prefix
  // widths learned from one request are guessed for the next, as a
  // long-running encoder would.
  static typename E::encoder_context context;

  // The encoded message can be larger than the payload (an unpacked field
  // arriving packed, say), so the buffer grows until it fits.
  std::string buffer(payload.size() * 2 + 64, '\0');
  for (;;) {
    bool ok = true;
    const wolaz::expected<std::size_t> size = wolaz::internal_encode<E>(
        wolaz::span<char>(&buffer[0], buffer.size()), context,
        [&](E& out) { Encode(*decoded, out, ok); });
    if (!ok) {
      response->set_parse_error("malformed submessage");
      return;
    }
    if (size) {
      buffer.resize(*size);
      *response->mutable_protobuf_payload() = std::move(buffer);
      return;
    }
    if (size.error() != wolaz::err::buffer_full) {
      response->set_serialize_error(std::string(size.error()));
      return;
    }
    buffer.resize(buffer.size() * 2);
  }
}

void HandleRequest(const ConformanceRequest& request,
                   ConformanceResponse* response) {
  // wolaz only reads and writes the binary wire format.
  switch (request.requested_output_format()) {
    case conformance::PROTOBUF:
      break;
    case conformance::JSON:
      response->set_skipped("wolaz has no JSON support");
      return;
    case conformance::TEXT_FORMAT:
      response->set_skipped("wolaz has no text-format support");
      return;
    default:
      response->set_runtime_error("unrecognised requested_output_format");
      return;
  }

  switch (request.payload_case()) {
    case ConformanceRequest::kProtobufPayload:
      break;
    case ConformanceRequest::kJsonPayload:
      response->set_skipped("wolaz has no JSON parser");
      return;
    case ConformanceRequest::kTextPayload:
      response->set_skipped("wolaz has no text-format parser");
      return;
    default:
      response->set_runtime_error("request has no recognised payload");
      return;
  }

  const std::string& type = request.message_type();
  const std::string& payload = request.protobuf_payload();

  if (type == "protobuf_test_messages.proto3.TestAllTypesProto3") {
    DecodeAndReencode<w3::TestAllTypesProto3,
                      e3::TestAllTypesProto3>(payload, response);
  } else if (type == "protobuf_test_messages.proto2.TestAllTypesProto2") {
    DecodeAndReencode<w2::TestAllTypesProto2,
                      e2::TestAllTypesProto2>(payload, response);
  } else if (type ==
             "protobuf_test_messages.proto2.TestAllRequiredTypesProto2") {
    DecodeAndReencode<w2::TestAllRequiredTypesProto2,
                      e2::TestAllRequiredTypesProto2>(payload,
                                                              response);
  } else if (type ==
             "protobuf_test_messages.editions.proto3.TestAllTypesProto3") {
    DecodeAndReencode<we3::TestAllTypesProto3,
                      ee3::TestAllTypesProto3>(payload, response);
  } else if (type ==
             "protobuf_test_messages.editions.proto2.TestAllTypesProto2") {
    DecodeAndReencode<we2::TestAllTypesProto2,
                      ee2::TestAllTypesProto2>(payload, response);
  } else if (type == "protobuf_test_messages.editions.proto2."
                     "TestAllRequiredTypesProto2") {
    DecodeAndReencode<we2::TestAllRequiredTypesProto2,
                      ee2::TestAllRequiredTypesProto2>(payload,
                                                               response);
  } else if (type == "protobuf_test_messages.editions.TestAllTypesEdition2023") {
    DecodeAndReencode<wed::TestAllTypesEdition2023,
                      eed::TestAllTypesEdition2023>(payload, response);
  } else {
    // TestAllTypesEditionUnstable is in edition UNSTABLE, which is beyond the
    // plugin's maximum edition, 2023.
    response->set_skipped("unsupported message type: " + type);
  }
}

}  // namespace

int main() {
  int handled = 0;
  for (;;) {
    std::uint32_t length = 0;
    if (!ReadExactly(&length, sizeof length)) break;  // harness closed stdin

    std::string encoded_request(length, '\0');
    if (length > 0 && !ReadExactly(&encoded_request[0], length)) {
      std::fprintf(stderr, "wolaz_encode_conformer: truncated request body\n");
      return 1;
    }

    ConformanceRequest request;
    if (!request.ParseFromString(encoded_request)) {
      std::fprintf(stderr,
                   "wolaz_encode_conformer: unparseable ConformanceRequest\n");
      return 1;
    }

    ConformanceResponse response;
    HandleRequest(request, &response);

    std::string encoded_response;
    if (!response.SerializeToString(&encoded_response)) {
      std::fprintf(stderr,
                   "wolaz_encode_conformer: response could not be encoded\n");
      return 1;
    }

    const std::uint32_t out_length =
        static_cast<std::uint32_t>(encoded_response.size());
    WriteExactly(&out_length, sizeof out_length);
    WriteExactly(encoded_response.data(), encoded_response.size());
    std::fflush(stdout);
    ++handled;
  }

  std::fprintf(stderr, "wolaz_encode_conformer: %d requests handled\n",
               handled);
  return 0;
}
