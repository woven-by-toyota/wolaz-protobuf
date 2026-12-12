// Wolaz protobuf runtime: non-template wire-format helpers.
//
// These live out of line so that they are compiled once instead of in every
// translation unit that includes a generated header. The readers that every
// decode spends its time in are inline in wolaz.hpp instead.

#include "wolaz.hpp"

#include <array>

namespace wolaz {

namespace {

// The wire-format constants, shared with the inline readers in wolaz.hpp.
using detail::bits_per_byte;
using detail::byte_at;
using detail::byte_mask;
using detail::fixed32_size;
using detail::fixed64_size;
using detail::tag_wire_type_bits;
using detail::varint_bits_per_byte;
using detail::varint_continuation_bit;
using detail::varint_payload_mask;

}  // namespace

// cursor

// Groups nest, and each must be closed by an end tag with its own field
// number. Rather than recursing, the field numbers of the open groups are
// kept on a fixed-size stack, bounded by the recursion limit.
optional<std::size_t> cursor::find_group_end(
    const std::uint32_t field, const std::int32_t depth) noexcept {
  std::array<std::uint32_t, static_cast<std::size_t>(max_recursion_depth)>
      open{};
  std::size_t count{0U};
  optional<std::size_t> end_tag{};
  bool ok{depth < max_recursion_depth};
  if (ok) {
    open[0U] = field;
    count = 1U;
  }
  while (ok && (count > 0U)) {
    const std::size_t tag_start{pos_};
    const field_tag tag{read_tag()};
    if (tag.status != tag_status::ok) {
      ok = false;  // end of input, or a malformed tag, before the end tag
    } else if (tag.wire == wire_type::egroup) {
      // Only the matching field number closes the innermost group.
      ok = (tag.field == open[count - 1U]);
      --count;
      if (ok && (count == 0U)) {
        end_tag = optional<std::size_t>{tag_start};
      }
    } else if (tag.wire == wire_type::sgroup) {
      ok = (count < open.size()) &&
           ((depth + static_cast<std::int32_t>(count)) < max_recursion_depth);
      if (ok) {
        open[count] = tag.field;
        ++count;
      }
    } else {
      ok = skip_scalar(tag.wire);
    }
  }
  return ok ? end_tag : optional<std::size_t>{};
}

optional<string_view> cursor::read_group(const std::uint32_t field,
                                         const std::int32_t depth) noexcept {
  const std::size_t start{pos_};
  const optional<std::size_t> end{find_group_end(field, depth)};
  return end.has_value()
             ? optional<string_view>{buf_.substr(start, *end - start)}
             : optional<string_view>{};
}

// Encoding

std::size_t varint_size(const std::uint64_t v) noexcept {
  std::size_t size{1U};
  std::uint64_t rest{v >> varint_bits_per_byte};
  while (rest != 0U) {
    ++size;
    rest >>= varint_bits_per_byte;
  }
  return size;
}

void writer::write_byte(const std::uint32_t byte) noexcept {
  if (failed_ || (remaining() == 0U)) {
    fail();
  } else {
    buf_[pos_] = static_cast<char>(static_cast<std::uint8_t>(byte));
    ++pos_;
  }
}

void writer::write_varint(const std::uint64_t v) noexcept {
  std::uint64_t rest{v};
  while (rest > varint_payload_mask) {
    write_byte(static_cast<std::uint32_t>(rest & varint_payload_mask) |
               varint_continuation_bit);
    rest >>= varint_bits_per_byte;
  }
  write_byte(static_cast<std::uint32_t>(rest));
}

void writer::write_tag(const std::uint32_t field,
                       const wire_type wire) noexcept {
  const std::uint32_t tag{(field << tag_wire_type_bits) |
                          static_cast<std::uint32_t>(wire)};
  write_varint(tag);
}

void writer::write_fixed32(const std::uint32_t v) noexcept {
  for (std::uint32_t i{0U}; i < static_cast<std::uint32_t>(fixed32_size);
       ++i) {
    write_byte((v >> (bits_per_byte * i)) & byte_mask);
  }
}

void writer::write_fixed64(const std::uint64_t v) noexcept {
  for (std::uint32_t i{0U}; i < static_cast<std::uint32_t>(fixed64_size);
       ++i) {
    write_byte(static_cast<std::uint32_t>((v >> (bits_per_byte * i)) &
                                          byte_mask));
  }
}

void writer::write_bytes(const string_view bytes) noexcept {
  if (failed_ || (remaining() < bytes.size())) {
    fail();
  } else if (!bytes.empty()) {
    static_cast<void>(std::memcpy(&buf_[pos_], bytes.data(), bytes.size()));
    pos_ += bytes.size();
  } else {
    // Nothing to write.
  }
}

void writer::put_varint(const std::size_t at, const std::uint64_t v,
                        const std::size_t width) noexcept {
  std::uint64_t rest{v};
  for (std::size_t i{0U}; i < width; ++i) {
    std::uint32_t byte{static_cast<std::uint32_t>(rest & varint_payload_mask)};
    rest >>= varint_bits_per_byte;
    if ((i + 1U) < width) {
      byte |= varint_continuation_bit;
    }
    buf_[at + i] = static_cast<char>(static_cast<std::uint8_t>(byte));
  }
}

len_mark writer::begin_len(const std::uint32_t field,
                           len_width& guess) noexcept {
  write_tag(field, wire_type::len);
  // Never reserve more than the widest length that could still fit.
  const std::size_t widest{varint_size(static_cast<std::uint64_t>(remaining()))};
  const std::size_t guessed{guess.guess()};
  const std::size_t width{(guessed < widest) ? guessed : widest};
  if (failed_ || (remaining() < width)) {
    fail();
  } else {
    pos_ += width;
  }
  return len_mark{pos_, width, std::addressof(guess)};
}

void writer::end_len(const len_mark mark) noexcept {
  if (!failed_) {
    const std::size_t length{pos_ - mark.body};
    const std::size_t width{varint_size(static_cast<std::uint64_t>(length))};
    const std::size_t prefix{mark.body - mark.width};
    if ((width > mark.width) && (remaining() < (width - mark.width))) {
      fail();
    } else {
      if ((width != mark.width) && (length != 0U)) {
        // The guess was wrong: move the body to just after the real prefix.
        static_cast<void>(
            std::memmove(&buf_[prefix + width], &buf_[mark.body], length));
      }
      pos_ = prefix + width + length;
      put_varint(prefix, static_cast<std::uint64_t>(length), width);
      mark.guess->remember(width);
    }
  }
}

// UTF-8 validation
//
// Checks each sequence against the table of well-formed UTF-8 byte sequences
// (Unicode Standard, Table 3-7), which is RFC 3629's grammar: it rejects
// over-long encodings, surrogates (U+D800..U+DFFF) and anything above
// U+10FFFF, all of which the conformance suite exercises.

namespace {

// A range of lead bytes, the length of the sequences they start, and the
// range permitted for the sequence's second byte. Every later byte is a plain
// continuation byte.
struct utf8_lead {
  std::uint32_t lead_min;
  std::uint32_t lead_max;
  std::size_t length;
  std::uint32_t second_min;
  std::uint32_t second_max;
};

constexpr std::array<utf8_lead, 8U> utf8_leads{{
    {0xC2U, 0xDFU, 2U, 0x80U, 0xBFU},
    {0xE0U, 0xE0U, 3U, 0xA0U, 0xBFU},  // excludes over-long 3-byte forms
    {0xE1U, 0xECU, 3U, 0x80U, 0xBFU},
    {0xEDU, 0xEDU, 3U, 0x80U, 0x9FU},  // excludes surrogates
    {0xEEU, 0xEFU, 3U, 0x80U, 0xBFU},
    {0xF0U, 0xF0U, 4U, 0x90U, 0xBFU},  // excludes over-long 4-byte forms
    {0xF1U, 0xF3U, 4U, 0x80U, 0xBFU},
    {0xF4U, 0xF4U, 4U, 0x80U, 0x8FU},  // caps at U+10FFFF
}};

constexpr std::uint32_t utf8_ascii_max{0x7FU};
constexpr std::uint32_t utf8_continuation_min{0x80U};
constexpr std::uint32_t utf8_continuation_max{0xBFU};

// The table row for lead byte `b`. Nothing for 0x80..0xC1 and 0xF5..0xFF,
// which never start a sequence.
optional<utf8_lead> find_utf8_lead(const std::uint32_t b) noexcept {
  optional<utf8_lead> found{};
  for (const utf8_lead& row : utf8_leads) {
    if ((b >= row.lead_min) && (b <= row.lead_max)) {
      found = optional<utf8_lead>{row};
    }
  }
  return found;
}

// The length of the multi-byte sequence starting at `s[i]`, or 0 if it is
// not well formed.
std::size_t utf8_sequence_length(const string_view s,
                                 const std::size_t i) noexcept {
  const optional<utf8_lead> lead{find_utf8_lead(byte_at(s, i))};
  bool valid{lead.has_value() && ((s.size() - i) >= lead->length)};
  if (valid) {
    const std::uint32_t second{byte_at(s, i + 1U)};
    valid = (second >= lead->second_min) && (second <= lead->second_max);
  }
  for (std::size_t k{2U}; valid && (k < lead->length); ++k) {
    const std::uint32_t next{byte_at(s, i + k)};
    valid = (next >= utf8_continuation_min) && (next <= utf8_continuation_max);
  }
  return valid ? lead->length : 0U;
}

}  // namespace

bool is_valid_utf8(const string_view s) noexcept {
  bool valid{true};
  std::size_t i{0U};
  while (valid && (i < s.size())) {
    if (byte_at(s, i) <= utf8_ascii_max) {
      ++i;
    } else {
      const std::size_t length{utf8_sequence_length(s, i)};
      valid = (length != 0U);
      i += length;
    }
  }
  return valid;
}

}  // namespace wolaz
