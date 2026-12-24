// Wolaz Protobuf runtime library
//
// Deviations from the AUTOSAR C++14 guidelines are noted in comments.

#ifndef WOLAZ_HPP
#define WOLAZ_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ios>
#include <iosfwd>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

// WOLAZ_NONALLOCATING marks a function that never allocates or frees heap
// memory, for Clang's function effect analysis (Clang 19 and later):
// https://clang.llvm.org/docs/FunctionEffectAnalysis.html
// With -Wfunction-effects, Clang checks that each such function, and
// everything it calls, does no heap allocation, throws nothing and makes no
// indirect call to unchecked code. Other compilers do not know the attribute,
// so for them the macro is empty.
//
// Functions that call the caller's code, such as encode() and the encoder
// methods that take a fill callback, are not marked: what the callback does is
// up to the caller.
//
// A macro, deviating from A16-0-1, because only some compilers have the
// attribute, and the others warn about it.
#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nonallocating)
#define WOLAZ_NONALLOCATING [[clang::nonallocating]]
#endif
#endif
#ifndef WOLAZ_NONALLOCATING
#define WOLAZ_NONALLOCATING
#endif

// The runtime and the code generated against it are C++14. The newer library
// types they need, optional and string_view from C++17, span from C++20 and
// expected from C++23, are provided below as minimal versions in namespace
// wolaz.
// They are used even when compiling as C++17 or later, so that the runtime's
// out-of-line functions have the same signatures whichever standard each
// translation unit uses.

namespace wolaz {

// C++17 type-trait helpers

template <class...>
struct make_void {
  using type = void;
};
template <class... T>
using void_t = typename make_void<T...>::type;

template <bool B>
using bool_constant = std::integral_constant<bool, B>;

namespace detail {

// The length of a NUL-terminated string. constexpr, so that a string_view
// built from a string literal is constant-initialized.
constexpr std::size_t c_string_length(const char* const s) noexcept
    WOLAZ_NONALLOCATING {
  std::size_t n{0U};
  while (s[n] != '\0') {
    ++n;
  }
  return n;
}

}  // namespace detail

// Wolaz C++14 string_view
//
// Similar to https://en.cppreference.com/cpp/header/string_view
//
// A non-owning view of a run of chars, like C++17 string_view, with only
// what Wolaz needs. It converts from anything with char data() and size()
// such as std::string or std::string_view, and explicitly to std::string.
class string_view final {
 public:
  using value_type = char;
  using size_type = std::size_t;
  using const_iterator = const char*;
  using iterator = const_iterator;

  constexpr string_view() noexcept
      WOLAZ_NONALLOCATING : data_{nullptr}, size_{0U} {}
  constexpr string_view(const char* const chars, const size_type count) noexcept
      WOLAZ_NONALLOCATING
      : data_{chars}, size_{count} {}
  // Implicit, like std::string_view's, so that string literals convert.
  constexpr string_view(const char* const s) noexcept WOLAZ_NONALLOCATING
      : data_{s}, size_{detail::c_string_length(s)} {}

  // From any other contiguous char container, such as std::string.
  template <class S,
            class = typename std::enable_if<
                (!std::is_same<typename std::decay<S>::type,
                               string_view>::value) &&
                std::is_convertible<decltype(std::declval<const S&>().data()),
                                    const char*>::value>::type,
            class = decltype(std::declval<const S&>().size())>
  string_view(const S& s) noexcept
      WOLAZ_NONALLOCATING : data_{s.data()}, size_{s.size()} {}

  constexpr const char* data() const noexcept
      WOLAZ_NONALLOCATING { return data_; }
  constexpr size_type size() const noexcept
      WOLAZ_NONALLOCATING { return size_; }
  constexpr size_type length() const noexcept
      WOLAZ_NONALLOCATING { return size_; }
  constexpr bool empty() const noexcept
      WOLAZ_NONALLOCATING { return size_ == 0U; }

  // Pointers into the viewed chars, so a view works with range-for and the
  // standard algorithms. end() is the one use of pointer arithmetic (deviation
  // from M5-0-15). For an empty default-constructed
  // view both are nullptr, and nullptr + 0 is well defined.
  constexpr const_iterator begin() const noexcept
      WOLAZ_NONALLOCATING { return data_; }
  constexpr const_iterator end() const noexcept
      WOLAZ_NONALLOCATING { return data_ + size_; }
  constexpr char operator[](const size_type i) const noexcept
      WOLAZ_NONALLOCATING {
    return data_[i];
  }

  // The `count` chars starting at `pos`. Requires pos + count <= size().
  constexpr string_view substr(const size_type pos,
                               const size_type count) const noexcept
                                   WOLAZ_NONALLOCATING {
    return (count == 0U) ? string_view{} : string_view{&data_[pos], count};
  }

  explicit operator std::string() const { return std::string(data_, size_); }

  friend bool operator==(const string_view a, const string_view b) noexcept
      WOLAZ_NONALLOCATING {
    return (a.size_ == b.size_) &&
           ((a.size_ == 0U) || (std::memcmp(a.data_, b.data_, a.size_) == 0));
  }
  friend bool operator!=(const string_view a, const string_view b) noexcept
      WOLAZ_NONALLOCATING {
    return !(a == b);
  }

 private:
  const char* data_;
  size_type size_;
};

// Writes the viewed chars. A template so that the stream need not be
// complete here: it is wherever this is actually used. std::streamsize is
// declared in <ios>; libstdc++'s <iosfwd> declares it too, but libc++'s does
// not.
template <class Ch, class Tr>
std::basic_ostream<Ch, Tr>& operator<<(std::basic_ostream<Ch, Tr>& os,
                                       const string_view s) {
  return os.write(s.data(), static_cast<std::streamsize>(s.size()));
}

// Wolaz C++14 span
//
// Similar to https://en.cppreference.com/cpp/header/span
//
// A non-owning view of a run of `T`, like C++20 std::span with a dynamic
// extent, with only what encode() and decode() need: `span<char>` is a buffer
// to write into, `span<const char>` bytes to read. It converts from a C array,
// from anything with a `data()` returning `T*` (or a pointer convertible to
// it) and a `size()`, such as std::array, std::vector, std::string and
// wolaz::string_view, and from an explicit (pointer, size) pair.
//
// A string literal is a `const char` array whose last element is its NUL
// terminator, so a span of one includes the NUL: wrap literal bytes in a
// string_view with an explicit size instead.
template <class T>
class span final {
 public:
  using element_type = T;
  using value_type = typename std::remove_cv<T>::type;
  using size_type = std::size_t;
  using pointer = T*;
  using iterator = T*;

  constexpr span() noexcept WOLAZ_NONALLOCATING : data_{nullptr}, size_{0U} {}
  constexpr span(T* const elements, const size_type count) noexcept
      WOLAZ_NONALLOCATING
      : data_{elements}, size_{count} {}

  // All of `array`.
  template <std::size_t N>
  constexpr span(T (&array)[N]) noexcept
      WOLAZ_NONALLOCATING : data_{&array[0]}, size_{N} {}

  // All of `c`'s elements, for a `c` whose data() is a pointer to `T`. A
  // const container only converts to a span of const elements.
  template <class C,
            class = typename std::enable_if<
                (!std::is_same<typename std::remove_cv<C>::type,
                               span>::value) &&
                std::is_convertible<decltype(std::declval<C&>().data()),
                                    T*>::value>::type,
            class = decltype(std::declval<C&>().size())>
  span(C& c) noexcept WOLAZ_NONALLOCATING : data_{c.data()}, size_{c.size()} {}
  template <class C,
            class = typename std::enable_if<
                (!std::is_same<C, span>::value) &&
                std::is_convertible<decltype(std::declval<const C&>().data()),
                                    T*>::value>::type,
            class = decltype(std::declval<const C&>().size())>
  span(const C& c) noexcept
      WOLAZ_NONALLOCATING : data_{c.data()}, size_{c.size()} {}

  constexpr T* data() const noexcept WOLAZ_NONALLOCATING { return data_; }
  constexpr size_type size() const noexcept
      WOLAZ_NONALLOCATING { return size_; }
  constexpr bool empty() const noexcept
      WOLAZ_NONALLOCATING { return size_ == 0U; }

  // Pointers to the elements, so a span works with range-for and the
  // standard algorithms. end() is pointer arithmetic (deviation from
  // M5-0-15). For an empty default-constructed span
  // both are nullptr, and nullptr + 0 is well defined.
  constexpr iterator begin() const noexcept
      WOLAZ_NONALLOCATING { return data_; }
  constexpr iterator end() const noexcept
      WOLAZ_NONALLOCATING { return data_ + size_; }

 private:
  T* data_;
  size_type size_;
};

// Wolaz C++14 nullopt_t
//
// Similar to https://en.cppreference.com/cpp/utility/optional/nullopt_t
class nullopt_t final {
 public:
  explicit constexpr nullopt_t(std::int32_t) noexcept WOLAZ_NONALLOCATING {}
};

// Wolaz C++14 nullopt
//
// Similar to https://en.cppreference.com/cpp/utility/optional/nullopt
constexpr nullopt_t nullopt{0};

// Wolaz C++14 optional
//
// Similar to https://en.cppreference.com/w/cpp/header/optional
//
// Like C++17 std::optional, with only what generated code and its callers
// need. The value is held as a member, so `T` must be default-constructible,
// and an optional of a trivially copyable `T` is itself trivially copyable.
// It converts implicitly from a `T`, like std::optional,
// so `optional<int> x = 3` works (deviation from A12-1-4, see docs/DEVELOPMENT.md).
//
// value() differs from std::optional's: there are no exceptions, so an empty
// optional's value() is its default-constructed `T` instead of a throw.
template <class T>
class optional final {
  static_assert(std::is_default_constructible<T>::value,
                "wolaz::optional<T> requires a default-constructible T");
  // If wolaz were to support non-default-constructible T then that
  // would require more AUTOSAR deviations.

 public:
  using value_type = T;

  constexpr optional() noexcept(std::is_nothrow_default_constructible<T>::value)
      : value_(), has_{false} {}
  constexpr optional(nullopt_t) noexcept(
      std::is_nothrow_default_constructible<T>::value)
      : value_(), has_{false} {}

  // Implicit, like std::optional's, for any `T` including fundamental types
  // (deviation from A12-1-4).
  constexpr optional(const T& value) noexcept(
      std::is_nothrow_copy_constructible<T>::value)
      : value_(value), has_{true} {}

  optional& operator=(nullopt_t) noexcept(
      std::is_nothrow_default_constructible<T>::value &&
      std::is_nothrow_move_assignable<T>::value) {
    reset();
    return *this;
  }

  template <class... Args>
  T& emplace(Args&&... args) noexcept(
      std::is_nothrow_constructible<T, Args...>::value &&
      std::is_nothrow_move_assignable<T>::value) {
    value_ = T(std::forward<Args>(args)...);
    has_ = true;
    return value_;
  }
  void reset() noexcept(std::is_nothrow_default_constructible<T>::value &&
                        std::is_nothrow_move_assignable<T>::value) {
    value_ = T();
    has_ = false;
  }

  constexpr bool has_value() const noexcept { return has_; }
  explicit constexpr operator bool() const noexcept { return has_; }

  // The value, or for an empty optional the default `T`. Never throws.
  T& value() noexcept { return value_; }
  constexpr const T& value() const noexcept { return value_; }

  // Requires has_value().
  T& operator*() noexcept { return value_; }
  constexpr const T& operator*() const noexcept { return value_; }
  T* operator->() noexcept { return &value_; }
  constexpr const T* operator->() const noexcept { return &value_; }

  template <class U>
  constexpr T value_or(U&& fallback) const
      noexcept(std::is_nothrow_copy_constructible<T>::value &&
               std::is_nothrow_constructible<T, U&&>::value) {
    return has_ ? value_ : static_cast<T>(std::forward<U>(fallback));
  }

 private:
  T value_;
  bool has_;
};

namespace detail {
template <class Unused = void>
struct errors {
  static constexpr string_view truncated{"truncated input"};
  static constexpr string_view bad_varint{"malformed varint"};
  static constexpr string_view bad_tag{"malformed tag"};
  static constexpr string_view bad_wire_type{"unexpected wire type for field"};
  static constexpr string_view bad_length{
      "length delimiter exceeds remaining input"};
  static constexpr string_view unbalanced_group{"unbalanced group delimiters"};
  static constexpr string_view recursion_limit{"recursion limit exceeded"};
  static constexpr string_view invalid_utf8{"string field is not valid UTF-8"};
  // Encoding: the output buffer is too small for the message.
  static constexpr string_view buffer_full{"output buffer is too small"};
};
// C++17 makes constexpr static members inline, and deprecates these.
#if __cplusplus < 201703L
template <class Unused>
constexpr string_view errors<Unused>::truncated;
template <class Unused>
constexpr string_view errors<Unused>::bad_varint;
template <class Unused>
constexpr string_view errors<Unused>::bad_tag;
template <class Unused>
constexpr string_view errors<Unused>::bad_wire_type;
template <class Unused>
constexpr string_view errors<Unused>::bad_length;
template <class Unused>
constexpr string_view errors<Unused>::unbalanced_group;
template <class Unused>
constexpr string_view errors<Unused>::recursion_limit;
template <class Unused>
constexpr string_view errors<Unused>::invalid_utf8;
template <class Unused>
constexpr string_view errors<Unused>::buffer_full;
#endif
}  // namespace detail

// Errors
//
// An error is a `string_view` describing what went wrong. The messages are
// static strings, so a failed decode does not allocate. They are 
// constexpr, so they are usable from other translation units' static initializers.
//
// Compare an error against these with `==`, which compares the text.
//
// They are static members of a class template, so that each is a single
// object defined in this header, whichever standard each translation unit
// uses.
using err = detail::errors<>;

// Wolaz C++14 expected
//
// Similar to https://en.cppreference.com/cpp/utility/expected
//
// A minimal stand-in for C++23 `std::expected`, sufficient for generated code.
template <class T, class E = string_view>
class expected final {
 public:
  expected(const T& value) noexcept(
      std::is_nothrow_copy_constructible<T>::value &&
      std::is_nothrow_default_constructible<E>::value)
      : value_(value), err_() {}
  expected(const E& failure) noexcept(
      std::is_nothrow_default_constructible<T>::value &&
      std::is_nothrow_copy_constructible<E>::value)
      : value_(), err_(failure) {}

  explicit operator bool() const noexcept { return value_.has_value(); }
  bool has_value() const noexcept { return value_.has_value(); }

  // Requires has_value().
  T& operator*() noexcept { return *value_; }
  const T& operator*() const noexcept { return *value_; }
  T* operator->() noexcept { return &*value_; }
  const T* operator->() const noexcept { return &*value_; }

  // Empty when has_value().
  const E& error() const noexcept { return err_; }

 private:
  optional<T> value_;
  E err_;
};

// Wire format primitives

enum class wire_type : std::uint8_t {
  varint = 0U,
  i64 = 1U,
  len = 2U,
  sgroup = 3U,
  egroup = 4U,
  i32 = 5U,
};

// Matches the stock C++ implementation's limit, which the conformance suite
// relies on for its deeply-nested-message cases.
constexpr std::int32_t max_recursion_depth{100};

constexpr std::int64_t zigzag_decode64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  const std::uint64_t u{(v >> 1U) ^ (~(v & 1U) + 1U)};
  return static_cast<std::int64_t>(u);
}
constexpr std::int32_t zigzag_decode32(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  const std::uint32_t u{(v >> 1U) ^ (~(v & 1U) + 1U)};
  return static_cast<std::int32_t>(u);
}

// The IEEE 754 value with the given bit pattern (deviation from M3-9-3, see
// runtime/README.md).
inline float bits_to_float(const std::uint32_t b) noexcept WOLAZ_NONALLOCATING {
  static_assert(sizeof(float) == sizeof(std::uint32_t), "float is not 32-bit");
  float f{0.0F};
  static_cast<void>(std::memcpy(&f, &b, sizeof(f)));
  return f;
}
inline double bits_to_double(const std::uint64_t b) noexcept
    WOLAZ_NONALLOCATING {
  static_assert(sizeof(double) == sizeof(std::uint64_t),
                "double is not 64-bit");
  double d{0.0};
  static_cast<void>(std::memcpy(&d, &b, sizeof(d)));
  return d;
}

// The encoding counterparts of the functions above.

constexpr std::uint64_t zigzag_encode64(const std::int64_t v) noexcept
    WOLAZ_NONALLOCATING {
  const std::uint64_t u{static_cast<std::uint64_t>(v)};
  const std::uint64_t sign{(v < 0) ? std::numeric_limits<std::uint64_t>::max()
                                   : std::uint64_t{0U}};
  return (u << 1U) ^ sign;
}
constexpr std::uint32_t zigzag_encode32(const std::int32_t v) noexcept
    WOLAZ_NONALLOCATING {
  const std::uint32_t u{static_cast<std::uint32_t>(v)};
  const std::uint32_t sign{(v < 0) ? std::numeric_limits<std::uint32_t>::max()
                                   : std::uint32_t{0U}};
  return (u << 1U) ^ sign;
}

// The bit pattern of an IEEE 754 value (deviation from M3-9-3, see
// runtime/README.md).
inline std::uint32_t float_to_bits(const float f) noexcept WOLAZ_NONALLOCATING {
  std::uint32_t b{0U};
  static_cast<void>(std::memcpy(&b, &f, sizeof(b)));
  return b;
}
inline std::uint64_t double_to_bits(const double d) noexcept
    WOLAZ_NONALLOCATING {
  std::uint64_t b{0U};
  static_cast<void>(std::memcpy(&b, &d, sizeof(b)));
  return b;
}

// The number of bytes the varint encoding of `v` takes: 1 to 10.
std::size_t varint_size(const std::uint64_t v) noexcept WOLAZ_NONALLOCATING;

// Validates that `s` is well-formed UTF-8. Generated code checks a `string`
// field with this when the field requires it: always in proto3, never in
// proto2, and in editions as `features.utf8_validation` says.
bool is_valid_utf8(const string_view s) noexcept WOLAZ_NONALLOCATING;

// The result of cursor::read_tag().
enum class tag_status : std::uint8_t {
  ok,         // a tag was read
  end,        // clean end of input
  malformed,  // the input does not start with a valid tag
};

// A field tag. `field` and `wire` are meaningful only when `status` is ok.
// The 32-bit member comes first so that the struct is 8 bytes with no
// interior padding, which compilers return in one register.
struct field_tag {
  std::uint32_t field;
  tag_status status;
  wire_type wire;
};

namespace detail {

class validated_field_span_t;
struct validated_access;
template <class Codec>
class validated_packed_count;

// Varints carry seven bits per byte, low group first. The high bit of each
// byte says whether another byte follows.
constexpr std::uint64_t varint_payload_mask{0x7FU};
constexpr std::uint32_t varint_continuation_bit{0x80U};
constexpr std::uint32_t varint_bits_per_byte{7U};
// The tenth byte starts at bit 63, so it may only contribute its lowest bit.
constexpr std::uint32_t varint_tenth_byte_shift{63U};
constexpr std::uint32_t varint_max_bytes{10U};
// The largest final byte a tenth varint byte may be: 0 or 1.
constexpr std::uint32_t varint_tenth_byte_max{1U};
// A 32-bit value needs at most five groups of seven bits.
constexpr std::uint32_t varint32_max_bytes{5U};

// A tag is (field number << 3) | wire type.
constexpr std::uint32_t tag_wire_type_bits{3U};
constexpr std::uint32_t tag_wire_type_mask{0x7U};

constexpr std::size_t fixed32_size{4U};
constexpr std::size_t fixed64_size{8U};

// The byte at index `i` of `s`, as an unsigned value. The wire format is
// carried in `char` buffers so that it can be viewed directly from
// std::string; this is the one place that reinterprets a char as a byte.
inline std::uint32_t byte_at(const string_view s, const std::size_t i) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::uint8_t>(s[i]);
}

}  // namespace detail

// cursor: a non-owning read head over a byte range
//
// Every read either succeeds and advances past what it read, or fails and
// returns nothing. A failed read may leave the cursor anywhere in the
// input, so a caller stops reading after the first failure.

class cursor final {
 public:
  constexpr cursor() noexcept WOLAZ_NONALLOCATING : buf_{}, pos_{0U} {}
  explicit constexpr cursor(const string_view bytes) noexcept
      WOLAZ_NONALLOCATING
      : buf_{bytes}, pos_{0U} {}

  constexpr bool empty() const noexcept
      WOLAZ_NONALLOCATING { return pos_ >= buf_.size(); }
  constexpr std::size_t remaining() const noexcept WOLAZ_NONALLOCATING {
    return buf_.size() - pos_;
  }
  // The number of bytes read so far.
  constexpr std::size_t position() const noexcept
      WOLAZ_NONALLOCATING { return pos_; }

  optional<std::uint64_t> read_varint() noexcept WOLAZ_NONALLOCATING;
  // Reads a varint that must fit in 32 bits using no more than five bytes.
  // Tags get this stricter treatment: an overlong encoding whose value happens
  // to land in range is still malformed, and the conformance suite checks it.
  optional<std::uint32_t> read_varint32_strict() noexcept WOLAZ_NONALLOCATING;
  optional<std::uint32_t> read_fixed32() noexcept WOLAZ_NONALLOCATING;
  optional<std::uint64_t> read_fixed64() noexcept WOLAZ_NONALLOCATING;
  optional<string_view> read_bytes(const std::size_t count) noexcept
      WOLAZ_NONALLOCATING;
  optional<string_view> read_len_delim() noexcept WOLAZ_NONALLOCATING;

  field_tag read_tag() noexcept WOLAZ_NONALLOCATING;

  // Advances past the body of a field whose tag was just read. `depth` is the
  // nesting depth of the message the field belongs to, which limits how
  // deeply groups may nest.
  bool skip_field(const field_tag tag, const std::int32_t depth) noexcept
      WOLAZ_NONALLOCATING;

  // Reads the body of group `field`, whose start tag was just read: the
  // contents up to, but not including, the matching end tag. The cursor
  // ends up after the end tag. `depth` is as for skip_field().
  optional<string_view> read_group(const std::uint32_t field,
                                   const std::int32_t depth) noexcept
                                       WOLAZ_NONALLOCATING;

 private:
  friend struct detail::validated_access;

  // Skips the body of a field whose wire type is not a group delimiter.
  bool skip_scalar(const wire_type wire) noexcept WOLAZ_NONALLOCATING;
  // Skips to the end of group `field`, whose start tag was just read, and
  // returns the position of its end tag.
  optional<std::size_t> find_group_end(const std::uint32_t field,
                                       const std::int32_t depth) noexcept
                                           WOLAZ_NONALLOCATING;

  string_view buf_;
  std::size_t pos_;
};

namespace detail {

// Reads a varint that count_packed() has already validated.
struct validated_access final {
  static std::uint64_t read_varint(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const string_view bytes{c.buf_};
    std::size_t pos{c.pos_};
    const std::uint32_t first{byte_at(bytes, pos)};
    ++pos;
    if ((first & varint_continuation_bit) == 0U) {
      c.pos_ = pos;
      return first;
    }
    std::uint64_t value{first & varint_payload_mask};
    std::uint32_t shift{varint_bits_per_byte};
    std::uint32_t byte{0U};
    do {
      byte = byte_at(bytes, pos);
      ++pos;
      value |= static_cast<std::uint64_t>(byte & varint_payload_mask) << shift;
      if ((byte & varint_continuation_bit) != 0U) {
        shift += varint_bits_per_byte;
      }
    } while ((byte & varint_continuation_bit) != 0U);
    c.pos_ = pos;
    return value;
  }

  template <class Codec>
  static typename Codec::value_type read_value(cursor& c) noexcept
      WOLAZ_NONALLOCATING;
};

}  // namespace detail

// The readers every decode spends its time in are defined here rather than
// in wolaz.cpp, so that they can be inlined into generated parse() functions
// and iterators. Each works on local copies of the buffer and position:
// stores through `char` may alias the cursor's own members, so working on
// the members directly would make the compiler write the position back to
// memory after every byte.

inline optional<std::uint64_t> cursor::read_varint() noexcept
    WOLAZ_NONALLOCATING {
  const string_view buf{buf_};
  std::size_t pos{pos_};
  if (pos >= buf.size()) {
    return nullopt;
  }
  const std::uint32_t first{detail::byte_at(buf, pos)};
  ++pos;
  if ((first & detail::varint_continuation_bit) == 0U) {
    pos_ = pos;
    return optional<std::uint64_t>{static_cast<std::uint64_t>(first)};
  }
  std::uint64_t result{static_cast<std::uint64_t>(first) &
                       detail::varint_payload_mask};
  std::uint32_t shift{detail::varint_bits_per_byte};
  while (pos < buf.size()) {
    const std::uint32_t byte{detail::byte_at(buf, pos)};
    ++pos;
    // A tenth byte wider than one bit does not fit in 64 bits. Protobuf
    // requires over-long varints to be rejected rather than silently
    // truncated.
    if ((shift == detail::varint_tenth_byte_shift) &&
        (byte > detail::varint_tenth_byte_max)) {
      pos_ = pos;
      return nullopt;
    }
    result |= (static_cast<std::uint64_t>(byte) & detail::varint_payload_mask)
              << shift;
    if ((byte & detail::varint_continuation_bit) == 0U) {
      pos_ = pos;
      return optional<std::uint64_t>{result};
    }
    shift += detail::varint_bits_per_byte;
  }
  pos_ = pos;
  return nullopt;  // ran off the end mid-varint
}

inline optional<std::uint32_t> cursor::read_varint32_strict() noexcept
    WOLAZ_NONALLOCATING {
  const string_view buf{buf_};
  std::size_t pos{pos_};
  std::uint64_t result{0U};
  // Anything that asks for a sixth byte is either out of range or an
  // overlong encoding of an in-range value; both are malformed.
  for (std::uint32_t i{0U}; i < detail::varint32_max_bytes; ++i) {
    if (pos >= buf.size()) {
      pos_ = pos;
      return nullopt;
    }
    const std::uint32_t byte{detail::byte_at(buf, pos)};
    ++pos;
    const std::uint32_t shift{i * detail::varint_bits_per_byte};
    result |= (static_cast<std::uint64_t>(byte) & detail::varint_payload_mask)
              << shift;
    if ((byte & detail::varint_continuation_bit) == 0U) {
      pos_ = pos;
      if (result > std::numeric_limits<std::uint32_t>::max()) {
        return nullopt;
      }
      return optional<std::uint32_t>{static_cast<std::uint32_t>(result)};
    }
  }
  pos_ = pos;
  return nullopt;
}

// The bytes are combined one by one, little-endian, with constant shifts.
// That is correct on any host, and compilers merge it into one 4- or 8-byte
// load; a loop with a variable shift is not merged.
inline optional<std::uint32_t> cursor::read_fixed32() noexcept
    WOLAZ_NONALLOCATING {
  if (remaining() < detail::fixed32_size) {
    return nullopt;
  }
  const string_view buf{buf_};
  const std::size_t pos{pos_};
  const std::uint32_t v{detail::byte_at(buf, pos) |
                        (detail::byte_at(buf, pos + 1U) << 8U) |
                        (detail::byte_at(buf, pos + 2U) << 16U) |
                        (detail::byte_at(buf, pos + 3U) << 24U)};
  pos_ = pos + detail::fixed32_size;
  return optional<std::uint32_t>{v};
}

inline optional<std::uint64_t> cursor::read_fixed64() noexcept
    WOLAZ_NONALLOCATING {
  if (remaining() < detail::fixed64_size) {
    return nullopt;
  }
  const string_view buf{buf_};
  const std::size_t pos{pos_};
  const std::uint64_t low{detail::byte_at(buf, pos) |
                          (detail::byte_at(buf, pos + 1U) << 8U) |
                          (detail::byte_at(buf, pos + 2U) << 16U) |
                          (detail::byte_at(buf, pos + 3U) << 24U)};
  const std::uint64_t high{detail::byte_at(buf, pos + 4U) |
                           (detail::byte_at(buf, pos + 5U) << 8U) |
                           (detail::byte_at(buf, pos + 6U) << 16U) |
                           (detail::byte_at(buf, pos + 7U) << 24U)};
  pos_ = pos + detail::fixed64_size;
  return optional<std::uint64_t>{low | (high << 32U)};
}

inline optional<string_view> cursor::read_bytes(
    const std::size_t count) noexcept WOLAZ_NONALLOCATING {
  if (remaining() < count) {
    return nullopt;
  }
  const string_view out{buf_.substr(pos_, count)};
  pos_ += count;
  return optional<string_view>{out};
}

inline optional<string_view> cursor::read_len_delim() noexcept
    WOLAZ_NONALLOCATING {
  const optional<std::uint64_t> len{read_varint()};
  if ((!len.has_value()) || (*len > remaining())) {
    return nullopt;
  }
  return read_bytes(static_cast<std::size_t>(*len));
}

inline field_tag cursor::read_tag() noexcept WOLAZ_NONALLOCATING {
  field_tag tag{0U, tag_status::malformed, wire_type::varint};
  if (empty()) {
    tag.status = tag_status::end;
  } else {
    // Most tags are one byte: fields 1 to 15.
    const std::uint32_t first{detail::byte_at(buf_, pos_)};
    optional<std::uint32_t> raw{};
    if ((first & detail::varint_continuation_bit) == 0U) {
      ++pos_;
      raw = optional<std::uint32_t>{first};
    } else {
      raw = read_varint32_strict();
    }
    if (raw.has_value()) {
      const std::uint32_t field{*raw >> detail::tag_wire_type_bits};
      const std::uint32_t wire{*raw & detail::tag_wire_type_mask};
      // Field 0 is never valid, and wire types 6 and 7 do not exist.
      if ((field != 0U) &&
          (wire <= static_cast<std::uint32_t>(wire_type::i32))) {
        tag.status = tag_status::ok;
        tag.field = field;
        tag.wire = static_cast<wire_type>(wire);
      }
    }
  }
  return tag;
}

inline bool cursor::skip_scalar(const wire_type wire) noexcept
    WOLAZ_NONALLOCATING {
  bool ok{false};
  switch (wire) {
    case wire_type::varint:
      ok = read_varint().has_value();
      break;
    case wire_type::i64:
      ok = read_bytes(detail::fixed64_size).has_value();
      break;
    case wire_type::i32:
      ok = read_bytes(detail::fixed32_size).has_value();
      break;
    case wire_type::len:
      ok = read_len_delim().has_value();
      break;
    case wire_type::sgroup:
    case wire_type::egroup:
    default:
      ok = false;
      break;
  }
  return ok;
}

inline bool cursor::skip_field(const field_tag tag,
                               const std::int32_t depth) noexcept
                                   WOLAZ_NONALLOCATING {
  bool ok{false};
  if (tag.wire == wire_type::sgroup) {
    ok = find_group_end(tag.field, depth).has_value();
  } else if (tag.wire == wire_type::egroup) {
    ok = false;  // an end tag with no matching start tag
  } else {
    ok = skip_scalar(tag.wire);
  }
  return ok;
}

// field_span: where one field's records lie within a message
//
// A generated parse() walks every record of a message once. For each
// repeated or submessage field it notes, in a field_span, where the field's
// first record starts, where its last record ends, how many records it has
// and how many elements they hold. The field's subrange or lazy then holds
// only that span of the message, so reading the field later does not walk
// the rest of the message. See DEVELOPMENT.md, "How fields are found".
class field_span final {
 public:
  constexpr field_span() noexcept WOLAZ_NONALLOCATING
      : begin_{0U}, end_{0U}, records_{0U}, elements_{0U}, validated_{true} {}

  // Records one record of the field, occupying [record_begin, record_end) of
  // the message and holding `elements` elements.
  void add(const std::size_t record_begin, const std::size_t record_end,
           const std::size_t elements) noexcept WOLAZ_NONALLOCATING {
    add_record(record_begin, record_end, elements);
    validated_ = false;
  }

  template <class Codec>
  void add_validated(const string_view message, const std::uint32_t field,
                     const std::size_t record_begin,
                     const std::size_t record_end,
                     const detail::validated_packed_count<Codec>& count) noexcept
                         WOLAZ_NONALLOCATING;

  constexpr bool all_records_validated() const noexcept
      WOLAZ_NONALLOCATING { return validated_; }

  // The part of `message` from the start of the first record to the end of
  // the last, which is empty if there were none.
  constexpr string_view of(const string_view message) const noexcept
      WOLAZ_NONALLOCATING {
    return message.substr(begin_, end_ - begin_);
  }
  constexpr std::size_t records() const noexcept
      WOLAZ_NONALLOCATING { return records_; }
  constexpr std::size_t elements() const noexcept
      WOLAZ_NONALLOCATING { return elements_; }

 private:
  void add_record(const std::size_t record_begin, const std::size_t record_end,
                  const std::size_t elements) noexcept WOLAZ_NONALLOCATING {
    if (records_ == 0U) {
      begin_ = record_begin;
    }
    end_ = record_end;
    ++records_;
    elements_ += elements;
  }
  std::size_t begin_;
  std::size_t end_;
  std::size_t records_;
  std::size_t elements_;
  bool validated_;
};

// len_width: the guess for the width of one field's LEN prefix
//
// A LEN record (a submessage, a map entry, or a packed repeated field) is
// prefixed with its length as a varint, and the width of that varint depends
// on the length, which is only known once the record has been written. The
// writer guesses the width, writes the record after it, and moves the record
// if the guess was wrong. See DEVELOPMENT.md, "LEN types".
//
// A len_width remembers the width its field last needed, so that the next
// message of the same shape is guessed right. Each generated encoder class
// has an `encoder_context` type holding one len_width per LEN field, and the
// contexts of its submessages; the caller owns the context, and keeps one per
// stream of similar messages. Nothing is stored in static memory. Guesses
// only affect speed: the bytes written are the same whatever is remembered.
class len_width final {
 public:
  constexpr len_width() noexcept WOLAZ_NONALLOCATING : width_{1U} {}

  constexpr std::size_t guess() const noexcept
      WOLAZ_NONALLOCATING { return width_; }
  void remember(const std::size_t width) noexcept WOLAZ_NONALLOCATING {
    width_ = static_cast<std::uint8_t>(width);
  }

 private:
  std::uint8_t width_;
};

// Where a LEN record's body starts, the width reserved for its prefix, and
// the guess to update once the real width is known.
struct len_mark {
  std::size_t body;
  std::size_t width;
  len_width* guess;
};

// writer: a write head over a buffer the caller owns
//
// Every write either fits, or marks the writer failed and writes nothing
// more. Generated encoders check nothing themselves: wolaz::encode() reports
// a failed writer as err::buffer_full.
class writer final {
 public:
  writer(char* const buffer, const std::size_t capacity) noexcept
      WOLAZ_NONALLOCATING
      : buf_{buffer}, cap_{capacity}, pos_{0U}, failed_{false} {}

  bool failed() const noexcept WOLAZ_NONALLOCATING { return failed_; }
  // The number of bytes written so far.
  std::size_t size() const noexcept WOLAZ_NONALLOCATING { return pos_; }

  void write_tag(const std::uint32_t field, const wire_type wire) noexcept
      WOLAZ_NONALLOCATING;
  void write_varint(const std::uint64_t v) noexcept WOLAZ_NONALLOCATING;
  void write_fixed32(const std::uint32_t v) noexcept WOLAZ_NONALLOCATING;
  void write_fixed64(const std::uint64_t v) noexcept WOLAZ_NONALLOCATING;
  void write_bytes(const string_view bytes) noexcept WOLAZ_NONALLOCATING;

  // Starts LEN record `field`: writes its tag and reserves the width `guess`
  // holds for its length.
  len_mark begin_len(const std::uint32_t field, len_width& guess) noexcept
      WOLAZ_NONALLOCATING;
  // Ends the LEN record `mark` started: moves the body if the guessed width
  // was wrong, writes the length, and remembers its width in the guess.
  void end_len(const len_mark mark) noexcept WOLAZ_NONALLOCATING;

  // One field, with its tag.
  template <class Codec>
  void write_field(const std::uint32_t field,
                   const typename Codec::value_type value) noexcept
                       WOLAZ_NONALLOCATING {
    write_tag(field, Codec::wire);
    Codec::write(*this, value);
  }
  // Every element of `values`, each as its own record.
  template <class Codec, class Range>
  void write_expanded(const std::uint32_t field, const Range& values) {
    for (const typename Codec::value_type v : values) {
      write_field<Codec>(field, v);
    }
  }
  // Every element of `values`, as one packed record; nothing if empty.
  template <class Codec, class Range>
  void write_packed(const std::uint32_t field, len_width& guess,
                    const Range& values) {
    if (std::begin(values) != std::end(values)) {
      const len_mark mark{begin_len(field, guess)};
      for (const typename Codec::value_type v : values) {
        Codec::write(*this, v);
      }
      end_len(mark);
    }
  }

 private:
  std::size_t remaining() const noexcept
      WOLAZ_NONALLOCATING { return cap_ - pos_; }
  // A failed writer also has no room left, so that fits() needs only one
  // comparison.
  void fail() noexcept WOLAZ_NONALLOCATING {
    failed_ = true;
    cap_ = pos_;
  }
  // Room for `count` more bytes. False on a writer that has failed, for any
  // `count` above zero.
  bool fits(const std::size_t count) const noexcept WOLAZ_NONALLOCATING {
    return remaining() >= count;
  }
  void write_byte(const std::uint32_t byte) noexcept WOLAZ_NONALLOCATING;
  // write_varint() near the end of the buffer, one byte at a time.
  void write_varint_near_end(const std::uint64_t v) noexcept
      WOLAZ_NONALLOCATING;
  // begin_len() and end_len() for the cases their inline parts do not
  // handle: near the end of the buffer, and a wrong or wide guess.
  len_mark begin_len_slow(len_width& guess) noexcept WOLAZ_NONALLOCATING;
  void end_len_slow(const len_mark mark) noexcept WOLAZ_NONALLOCATING;
  // Writes `v` as a varint of exactly `width` bytes at `at`.
  void put_varint(const std::size_t at, const std::uint64_t v,
                  const std::size_t width) noexcept WOLAZ_NONALLOCATING;

  char* buf_;
  std::size_t cap_;
  std::size_t pos_;
  bool failed_;
};

// The writes every encode spends its time in are inline, like the cursor's
// readers, and work on local copies of the buffer and position, so that the
// position is written back once per value rather than once per byte. Each
// checks for room once, up front.

inline void writer::write_varint(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  if (fits(detail::varint_max_bytes)) {
    char* const out{buf_};
    std::size_t pos{pos_};
    std::uint64_t rest{v};
    while (rest > detail::varint_payload_mask) {
      out[pos] = static_cast<char>(static_cast<std::uint8_t>(
          (rest & detail::varint_payload_mask) |
          detail::varint_continuation_bit));
      ++pos;
      rest >>= detail::varint_bits_per_byte;
    }
    out[pos] = static_cast<char>(static_cast<std::uint8_t>(rest));
    pos_ = pos + 1U;
  } else {
    write_varint_near_end(v);
  }
}

inline void writer::write_tag(const std::uint32_t field,
                              const wire_type wire) noexcept
                                  WOLAZ_NONALLOCATING {
  write_varint(static_cast<std::uint64_t>(
      (field << detail::tag_wire_type_bits) |
      static_cast<std::uint32_t>(wire)));
}

// Most LEN records are short, and their guess is one byte. Those are handled
// inline; anything else by begin_len_slow() and end_len_slow().
inline len_mark writer::begin_len(const std::uint32_t field,
                                  len_width& guess) noexcept
                                      WOLAZ_NONALLOCATING {
  write_tag(field, wire_type::len);
  if ((guess.guess() == 1U) && fits(detail::varint_max_bytes)) {
    ++pos_;
    return len_mark{pos_, 1U, std::addressof(guess)};
  }
  return begin_len_slow(guess);
}

inline void writer::end_len(const len_mark mark) noexcept WOLAZ_NONALLOCATING {
  const std::size_t length{pos_ - mark.body};
  if ((!failed_) && (mark.width == 1U) &&
      (length <= detail::varint_payload_mask)) {
    buf_[mark.body - 1U] = static_cast<char>(static_cast<std::uint8_t>(length));
  } else {
    end_len_slow(mark);
  }
}

// The bytes are stored one by one, little-endian, with constant shifts.
// That is correct on any host, and compilers merge it into one 4- or 8-byte
// store; a loop with a variable shift is not merged.
inline void writer::write_fixed32(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  if (fits(detail::fixed32_size)) {
    char* const out{&buf_[pos_]};
    out[0] = static_cast<char>(static_cast<std::uint8_t>(v));
    out[1] = static_cast<char>(static_cast<std::uint8_t>(v >> 8U));
    out[2] = static_cast<char>(static_cast<std::uint8_t>(v >> 16U));
    out[3] = static_cast<char>(static_cast<std::uint8_t>(v >> 24U));
    pos_ += detail::fixed32_size;
  } else {
    fail();
  }
}

inline void writer::write_fixed64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  if (fits(detail::fixed64_size)) {
    char* const out{&buf_[pos_]};
    out[0] = static_cast<char>(static_cast<std::uint8_t>(v));
    out[1] = static_cast<char>(static_cast<std::uint8_t>(v >> 8U));
    out[2] = static_cast<char>(static_cast<std::uint8_t>(v >> 16U));
    out[3] = static_cast<char>(static_cast<std::uint8_t>(v >> 24U));
    out[4] = static_cast<char>(static_cast<std::uint8_t>(v >> 32U));
    out[5] = static_cast<char>(static_cast<std::uint8_t>(v >> 40U));
    out[6] = static_cast<char>(static_cast<std::uint8_t>(v >> 48U));
    out[7] = static_cast<char>(static_cast<std::uint8_t>(v >> 56U));
    pos_ += detail::fixed64_size;
  } else {
    fail();
  }
}

inline void writer::write_bytes(const string_view bytes) noexcept
    WOLAZ_NONALLOCATING {
  if (!fits(bytes.size())) {
    fail();
  } else if (!bytes.empty()) {
    static_cast<void>(std::memcpy(&buf_[pos_], bytes.data(), bytes.size()));
    pos_ += bytes.size();
  } else {
    // Nothing to write.
  }
}

// True if `value` is the default of its type, which a field without presence
// (a proto3 singular field, say) does not encode, as stock protobuf does not.
// For floating point that means +0.0 exactly: -0.0 is encoded.
template <class T>
constexpr bool is_default_value(const T value) noexcept WOLAZ_NONALLOCATING {
  return value == T{};
}
inline bool is_default_value(const float value) noexcept WOLAZ_NONALLOCATING {
  return float_to_bits(value) == 0U;
}
inline bool is_default_value(const double value) noexcept WOLAZ_NONALLOCATING {
  return double_to_bits(value) == 0U;
}
inline bool is_default_value(const string_view value) noexcept
    WOLAZ_NONALLOCATING {
  return value.empty();
}

// Selects a generated message type's `parse()` overload, which is found by
// argument-dependent lookup in the message's namespace.
template <class M>
class type_tag final {};

// An undecoded submessage
//
// Call `get()` to decode the submessage when needed.
//
// A message type cannot contain itself by value, and protobuf definitions are
// freely recursive (`TestAllTypesProto3.NestedMessage` has a field of
// type `TestAllTypesProto3`). Stock protobuf solves this with heap-allocated
// children, which is exactly what this library exists to avoid.
//
// Instead a submessage field holds only the view of its own encoded bytes.
// `lazy<M>` is therefore the same size regardless of `M`, which breaks the
// recursion, and it is also the laziest possible representation: a nested
// message costs nothing until the caller asks for it.
template <class M>
class lazy final {
 public:
  constexpr lazy() noexcept WOLAZ_NONALLOCATING
      : bytes_{},
        parent_{},
        field_{0U},
        depth_{0},
        present_{false},
        group_{false} {}

  // A single, already-isolated body: one element of a repeated field, or a
  // singular message field that occurred exactly once.
  lazy(const string_view body, const std::int32_t nesting) noexcept
      WOLAZ_NONALLOCATING
      : bytes_{body},
        parent_{},
        field_{0U},
        depth_{nesting},
        present_{true},
        group_{false} {}

  // All occurrences of `field` within `parent`, which is the enclosing
  // message or the part of it holding every occurrence; `body` is the final
  // occurrence.
  lazy(const string_view parent, const std::uint32_t field,
       const std::int32_t nesting, const bool group,
       const string_view body) noexcept WOLAZ_NONALLOCATING
      : bytes_{body},
        parent_{parent},
        field_{field},
        depth_{nesting},
        present_{true},
        group_{group} {}

  explicit operator bool() const noexcept
      WOLAZ_NONALLOCATING { return present_; }
  bool has_value() const noexcept WOLAZ_NONALLOCATING { return present_; }

  // The still-encoded bytes of the final occurrence.
  string_view bytes() const noexcept WOLAZ_NONALLOCATING { return bytes_; }
  // The nesting depth of the submessage.
  std::int32_t depth() const noexcept WOLAZ_NONALLOCATING { return depth_; }

  // Decodes and validates the submessage. Cheap enough to call repeatedly,
  // but each call re-walks the submessage, so hold on to the result if you
  // need it twice.
  //
  // Returns an `expected<M>` containing either the decoded submessage, or an error if
  // decoding fails.
  expected<M> get() const noexcept WOLAZ_NONALLOCATING {
    return parse(type_tag<M>{}, bytes_, depth_);
  }
  expected<M> operator*() const noexcept WOLAZ_NONALLOCATING { return get(); }

  // Calls `f(string_view body)` once per occurrence, in wire order. Decode
  // each body with `internal_decode<M>(body, depth())`, so that it counts
  // towards the recursion limit at its real depth.
  //
  // Stops and returns false as soon as `f` does. For a field that occurred
  // once, which is the usual case, this calls `f` directly; only a field that
  // occurred more than once walks the span of the message holding them.
  //
  // Merging
  //
  // The wire format permits a *singular* message field to appear more than
  // once, in which case the occurrences merge (scalars last-wins, repeated fields
  // concatenate, submessages merge recursively). Merging in memory would mean
  // allocating somewhere to hold the combined result, so instead a singular
  // message field remembers where to find all of its occurrences.
  //
  // `get()` decodes the final occurrence, which is the one that wins for every
  // scalar. If a field may legitimately arrive split across occurrences and you
  // need the merged view, decode each occurrence from `for_each_occurrence` in
  // turn, with internal_decode() at depth(): applying them in order gives the
  // merged result.
  template <class F>
  bool for_each_occurrence(F&& f) const {
    bool keep_going{true};
    if (!present_) {
      // No occurrences.
    } else if (parent_.empty()) {
      keep_going = f(bytes_);
    } else {
      cursor c{parent_};
      bool done{false};
      while (!done) {
        const field_tag tag{c.read_tag()};
        if (tag.status != tag_status::ok) {
          done = true;
        } else if ((tag.field != field_) ||
                   (tag.wire != (group_ ? wire_type::sgroup : wire_type::len))) {
          // Another field, or this one with a wire type it cannot have, which
          // parse() skipped too.
          done = !c.skip_field(tag, depth_);
        } else {
          const optional<string_view> body{
              group_ ? c.read_group(tag.field, depth_) : c.read_len_delim()};
          if (!body.has_value()) {
            done = true;
          } else if (!f(*body)) {
            keep_going = false;
            done = true;
          } else {
            // On to the next occurrence.
          }
        }
      }
    }
    return keep_going;
  }

 private:
  string_view bytes_;
  string_view parent_;
  std::uint32_t field_;
  std::int32_t depth_;
  bool present_;
  bool group_;
};

// Field codecs
//
// A codec maps a protobuf field type onto a C++ value type and knows how to
// read it. `subrange` is parameterised on codecs rather than C++
// types because the C++ type alone is ambiguous: int64, sint64 and sfixed64 all
// surface as std::int64_t but use three different encodings.

namespace detail {

constexpr std::int32_t varint_to_int32(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::int32_t>(v);
}
constexpr std::int64_t varint_to_int64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::int64_t>(v);
}
constexpr std::uint32_t varint_to_uint32(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::uint32_t>(v);
}
constexpr std::uint64_t varint_to_uint64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::int32_t varint_to_sint32(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return zigzag_decode32(static_cast<std::uint32_t>(v));
}
constexpr std::int64_t varint_to_sint64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return zigzag_decode64(v);
}
constexpr bool varint_to_bool(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v != 0U;
}

constexpr std::uint32_t fixed32_to_uint32(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::int32_t fixed32_to_int32(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::int32_t>(v);
}
constexpr std::uint64_t fixed64_to_uint64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::int64_t fixed64_to_int64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::int64_t>(v);
}

// The encoding direction. A negative int32 is sign-extended to 64 bits, as
// the wire format requires.
constexpr std::uint64_t int32_to_varint(const std::int32_t v) noexcept
    WOLAZ_NONALLOCATING {
  const std::int64_t wide{v};
  return static_cast<std::uint64_t>(wide);
}
constexpr std::uint64_t int64_to_varint(const std::int64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::uint64_t>(v);
}
constexpr std::uint64_t uint32_to_varint(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::uint64_t uint64_to_varint(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::uint64_t sint32_to_varint(const std::int32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return zigzag_encode32(v);
}
constexpr std::uint64_t sint64_to_varint(const std::int64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return zigzag_encode64(v);
}
constexpr std::uint64_t bool_to_varint(const bool v) noexcept
    WOLAZ_NONALLOCATING {
  return v ? 1U : 0U;
}
constexpr std::uint32_t uint32_to_fixed32(const std::uint32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::uint32_t int32_to_fixed32(const std::int32_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::uint32_t>(v);
}
constexpr std::uint64_t uint64_to_fixed64(const std::uint64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return v;
}
constexpr std::uint64_t int64_to_fixed64(const std::int64_t v) noexcept
    WOLAZ_NONALLOCATING {
  return static_cast<std::uint64_t>(v);
}

}  // namespace detail

namespace codec {

// A field type encoded as a varint, converted to `T` by `Convert` and back
// by `ToWire`.
// The conversions are template arguments of non-allocating function type:
// only functions marked WOLAZ_NONALLOCATING convert to them.
template <class T, T (*Convert)(std::uint64_t) WOLAZ_NONALLOCATING,
          std::uint64_t (*ToWire)(T) WOLAZ_NONALLOCATING>
class varint final {
 public:
  using value_type = T;
  static constexpr wire_type wire{wire_type::varint};
  static constexpr bool packable{true};
  static optional<T> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const optional<std::uint64_t> v{c.read_varint()};
    return v.has_value() ? optional<T>{Convert(*v)} : optional<T>{};
  }
 private:
  friend struct detail::validated_access;
  static T read_validated(cursor& c) noexcept WOLAZ_NONALLOCATING {
    return Convert(detail::validated_access::read_varint(c));
  }
 public:
  static void write(writer& w, const T value) noexcept WOLAZ_NONALLOCATING {
    w.write_varint(ToWire(value));
  }
};

// A field type encoded as 4 little-endian bytes.
template <class T, T (*Convert)(std::uint32_t) WOLAZ_NONALLOCATING,
          std::uint32_t (*ToWire)(T) WOLAZ_NONALLOCATING>
class fixed32 final {
 public:
  using value_type = T;
  static constexpr wire_type wire{wire_type::i32};
  static constexpr bool packable{true};
  static optional<T> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const optional<std::uint32_t> v{c.read_fixed32()};
    return v.has_value() ? optional<T>{Convert(*v)} : optional<T>{};
  }
  static void write(writer& w, const T value) noexcept WOLAZ_NONALLOCATING {
    w.write_fixed32(ToWire(value));
  }
};

// A field type encoded as 8 little-endian bytes.
template <class T, T (*Convert)(std::uint64_t) WOLAZ_NONALLOCATING,
          std::uint64_t (*ToWire)(T) WOLAZ_NONALLOCATING>
class fixed64 final {
 public:
  using value_type = T;
  static constexpr wire_type wire{wire_type::i64};
  static constexpr bool packable{true};
  static optional<T> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const optional<std::uint64_t> v{c.read_fixed64()};
    return v.has_value() ? optional<T>{Convert(*v)} : optional<T>{};
  }
  static void write(writer& w, const T value) noexcept WOLAZ_NONALLOCATING {
    w.write_fixed64(ToWire(value));
  }
};

using int32_ = varint<std::int32_t, &detail::varint_to_int32,
                      &detail::int32_to_varint>;
using int64_ = varint<std::int64_t, &detail::varint_to_int64,
                      &detail::int64_to_varint>;
using uint32_ = varint<std::uint32_t, &detail::varint_to_uint32,
                       &detail::uint32_to_varint>;
using uint64_ = varint<std::uint64_t, &detail::varint_to_uint64,
                       &detail::uint64_to_varint>;
using sint32_ = varint<std::int32_t, &detail::varint_to_sint32,
                       &detail::sint32_to_varint>;
using sint64_ = varint<std::int64_t, &detail::varint_to_sint64,
                       &detail::sint64_to_varint>;
using bool_ = varint<bool, &detail::varint_to_bool, &detail::bool_to_varint>;
using fixed32_ = fixed32<std::uint32_t, &detail::fixed32_to_uint32,
                         &detail::uint32_to_fixed32>;
using sfixed32_ = fixed32<std::int32_t, &detail::fixed32_to_int32,
                          &detail::int32_to_fixed32>;
using float_ = fixed32<float, &bits_to_float, &float_to_bits>;
using fixed64_ = fixed64<std::uint64_t, &detail::fixed64_to_uint64,
                         &detail::uint64_to_fixed64>;
using sfixed64_ = fixed64<std::int64_t, &detail::fixed64_to_int64,
                          &detail::int64_to_fixed64>;
using double_ = fixed64<double, &bits_to_double, &double_to_bits>;

// Enums travel as varints of their 32-bit signed value.
//
// Wolaz treats every enum as open, including proto2 closed enums: any value
// on the wire is returned as is, even one no enumerator has (deviation from
// A7-2-1). Stock protobuf instead diverts an
// unrecognised value of a closed enum into its unknown-field set. Use the
// generated `<Enum>_IsValid()` to tell the two cases apart.
template <class E>
class enum_ final {
  static_assert(std::is_enum<E>::value, "enum_<E> requires an enum type");

 public:
  using value_type = E;
  static constexpr wire_type wire{wire_type::varint};
  static constexpr bool packable{true};
  static optional<E> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const optional<std::uint64_t> v{c.read_varint()};
    return v.has_value()
               ? optional<E>{static_cast<E>(detail::varint_to_int32(*v))}
               : optional<E>{};
  }
  static void write(writer& w, const E value) noexcept WOLAZ_NONALLOCATING {
    const std::int32_t number{static_cast<std::int32_t>(value)};
    w.write_varint(detail::int32_to_varint(number));
  }
};

// `bytes`: an uninterpreted length-delimited payload.
class bytes_ final {
 public:
  using value_type = string_view;
  static constexpr wire_type wire{wire_type::len};
  static constexpr bool packable{false};
  static constexpr bool is_string{true};
  static optional<string_view> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    return c.read_len_delim();
  }
  static void write(writer& w, const string_view value) noexcept
      WOLAZ_NONALLOCATING {
    w.write_varint(static_cast<std::uint64_t>(value.size()));
    w.write_bytes(value);
  }
};

// `string` that must be valid UTF-8. A `string` field that need not be, as in
// proto2, uses `bytes_`.
class string_ final {
 public:
  using value_type = string_view;
  static constexpr wire_type wire{wire_type::len};
  static constexpr bool packable{false};
  static constexpr bool is_string{true};
  static optional<string_view> read(cursor& c) noexcept WOLAZ_NONALLOCATING {
    const optional<string_view> s{c.read_len_delim()};
    return (s.has_value() && is_valid_utf8(*s)) ? s : optional<string_view>{};
  }
  // Not checked for UTF-8 when encoding, as stock protobuf does not.
  static void write(writer& w, const string_view value) noexcept
      WOLAZ_NONALLOCATING {
    bytes_::write(w, value);
  }
};

// A length-delimited submessage. Yields `lazy<M>`: iterating a repeated
// message field hands back undecoded views, so elements the caller never
// dereferences are never walked.
template <class M>
class message_ final {
 public:
  using value_type = lazy<M>;
  static constexpr wire_type wire{wire_type::len};
  static constexpr bool packable{false};
  static constexpr bool is_string{false};
};

// A proto2 group: the same payload as a submessage, delimited by matching
// start/end tags instead of a length prefix.
template <class M>
class group_ final {
 public:
  using value_type = lazy<M>;
  static constexpr wire_type wire{wire_type::sgroup};
  static constexpr bool packable{false};
  static constexpr bool is_string{false};
};

}  // namespace codec

namespace detail {

template <class Codec>
typename Codec::value_type validated_access::read_value(cursor& c) noexcept
    WOLAZ_NONALLOCATING {
  return Codec::read_validated(c);
}

template <wire_type W>
using wire_tag = std::integral_constant<wire_type, W>;

// A packed run of varints is well formed if it is a sequence of whole
// varints that each fit in 64 bits, exactly the varints read_varint()
// accepts. That can be checked, and the elements counted, from each byte's
// continuation bit, without assembling the values.
//
// The loop has no early exit and no data-dependent branches, so that it runs
// at a few cycles per byte: a malformed run is rare, and is still scanned to
// its end.
inline optional<std::size_t> count_packed(const string_view run,
                                          wire_tag<wire_type::varint>) noexcept
                                              WOLAZ_NONALLOCATING {
  std::size_t count{0U};
  // The bytes of the current varint before this one.
  std::uint32_t before{0U};
  bool too_long{false};
  const auto count_byte = [&run, &before, &too_long, &count](
                              const std::size_t i) noexcept
                                  WOLAZ_NONALLOCATING {
    const std::uint32_t byte{byte_at(run, i)};
    const bool last{(byte & varint_continuation_bit) == 0U};
    // A tenth byte above 1 makes the varint more than 64 bits, and so does
    // continuing past it.
    too_long = too_long || ((before == (varint_max_bytes - 1U)) &&
                            (byte > varint_tenth_byte_max));
    count += last ? 1U : 0U;
    before = last ? 0U : (before + 1U);
  };
  std::size_t i{0U};
  const std::size_t unrolled_end{run.size() - (run.size() % 4U)};
  for (; i < unrolled_end; i += 4U) {
    count_byte(i);
    count_byte(i + 1U);
    count_byte(i + 2U);
    count_byte(i + 3U);
  }
  for (; i < run.size(); ++i) {
    count_byte(i);
  }
  return ((!too_long) && (before == 0U)) ? optional<std::size_t>{count}
                                         : optional<std::size_t>{};
}

// Every 4 or 8 bytes are a fixed-width element, so a run is well formed if
// its length is a multiple of the width.
inline optional<std::size_t> count_packed(const string_view run,
                                          wire_tag<wire_type::i32>) noexcept
                                              WOLAZ_NONALLOCATING {
  return ((run.size() % fixed32_size) == 0U)
             ? optional<std::size_t>{run.size() / fixed32_size}
             : optional<std::size_t>{};
}
inline optional<std::size_t> count_packed(const string_view run,
                                          wire_tag<wire_type::i64>) noexcept
                                              WOLAZ_NONALLOCATING {
  return ((run.size() % fixed64_size) == 0U)
             ? optional<std::size_t>{run.size() / fixed64_size}
             : optional<std::size_t>{};
}

}  // namespace detail

// The number of elements in `run`, the payload of a packed repeated field,
// or nothing if it is not a whole number of well-formed elements of codec C.
// Every element of a codec's wire type that is well formed is a valid value
// of the codec, so this checks the run as C::read() would, element by
// element, without decoding the values.
template <class C>
optional<std::size_t> count_packed(const string_view run) noexcept
    WOLAZ_NONALLOCATING {
  return detail::count_packed(run, detail::wire_tag<C::wire>{});
}

namespace detail {

template <class Codec>
class validated_packed_count;
template <class Codec>
optional<validated_packed_count<Codec>> count_packed_validated(
    const string_view run) noexcept WOLAZ_NONALLOCATING;

class validated_field_span_t final {
 public:
  bool is_valid() const noexcept WOLAZ_NONALLOCATING { return valid_; }
  string_view payload() const noexcept WOLAZ_NONALLOCATING { return payload_; }
  std::size_t elements() const noexcept WOLAZ_NONALLOCATING { return elements_; }

 private:
  template <class>
  friend class validated_packed_count;

  constexpr validated_field_span_t() noexcept WOLAZ_NONALLOCATING
      : payload_{}, elements_{0U}, valid_{false} {}
  explicit validated_field_span_t(const string_view payload,
                                  const std::size_t elements) noexcept
                                      WOLAZ_NONALLOCATING
      : payload_{payload}, elements_{elements}, valid_{true} {}

  string_view payload_;
  std::size_t elements_;
  bool valid_;
};

template <class Codec>
class validated_packed_count final {
 public:
  validated_packed_count() noexcept WOLAZ_NONALLOCATING
      : elements_{0U}, token_{} {}
  std::size_t elements() const noexcept WOLAZ_NONALLOCATING { return elements_; }
  const validated_field_span_t& token() const noexcept
      WOLAZ_NONALLOCATING { return token_; }

 private:
  explicit validated_packed_count(const string_view payload,
                                  const std::size_t elements) noexcept
                                      WOLAZ_NONALLOCATING
      : elements_{elements}, token_{payload, elements} {}

  template <class C>
  friend optional<validated_packed_count<C>> count_packed_validated(
      const string_view run) noexcept WOLAZ_NONALLOCATING;

  std::size_t elements_;
  validated_field_span_t token_;
};

template <class Codec>
optional<validated_packed_count<Codec>> count_packed_validated(
    const string_view run) noexcept WOLAZ_NONALLOCATING {
  const auto count{count_packed(run, wire_tag<Codec::wire>{})};
  return count.has_value()
             ? optional<validated_packed_count<Codec>>{
                   validated_packed_count<Codec>{run, *count}}
             : optional<validated_packed_count<Codec>>{};
}

}  // namespace detail

template <class Codec>
void field_span::add_validated(
    const string_view message, const std::uint32_t field,
    const std::size_t record_begin, const std::size_t record_end,
    const detail::validated_packed_count<Codec>& count) noexcept
        WOLAZ_NONALLOCATING {
  if (!count.token().is_valid() || (record_begin > record_end) ||
      (record_end > message.size())) {
    return;
  }
  const string_view record{message.substr(record_begin,
                                           record_end - record_begin)};
  cursor input{record};
  const field_tag tag{input.read_tag()};
  const optional<string_view> payload{input.read_len_delim()};
  const string_view validated_payload{count.token().payload()};
  if ((tag.status == tag_status::ok) && (tag.field == field) &&
      (tag.wire == wire_type::len) && payload.has_value() && input.empty() &&
      (payload->data() == validated_payload.data()) &&
      (payload->size() == validated_payload.size()) &&
      (count.elements() == count.token().elements())) {
    add_record(record_begin, record_end, count.elements());
  } else {
    add(record_begin, record_end, count.elements());
  }
}

// Lets `subrange` be spelled either with an explicit codec
// (`subrange<codec::sint32_>`) or, where the C++ type is unambiguous, with the
// plain value type (`subrange<string_view>`).
template <class T, class = void>
struct default_codec;

template <>
struct default_codec<string_view> {
  using type = codec::bytes_;
};
template <>
struct default_codec<float> {
  using type = codec::float_;
};
template <>
struct default_codec<double> {
  using type = codec::double_;
};
template <>
struct default_codec<bool> {
  using type = codec::bool_;
};
template <>
struct default_codec<std::int32_t> {
  using type = codec::int32_;
};
template <>
struct default_codec<std::int64_t> {
  using type = codec::int64_;
};
template <>
struct default_codec<std::uint32_t> {
  using type = codec::uint32_;
};
template <>
struct default_codec<std::uint64_t> {
  using type = codec::uint64_;
};

namespace detail {
template <class T, class = void>
struct is_codec : std::false_type {};
template <class T>
struct is_codec<T, void_t<typename T::value_type, decltype(T::wire)>>
    : std::true_type {};

template <class T>
using resolve_codec_t =
    typename std::conditional<is_codec<T>::value, std::enable_if<true, T>,
                              default_codec<T>>::type::type;

// Per-codec properties are probed through traits that default sensibly, since
// not every codec declares every property.
template <class C, class = void>
struct is_string_codec : std::false_type {};
template <class C>
struct is_string_codec<C, void_t<decltype(C::is_string)>>
    : bool_constant<C::is_string> {};

// How a repeated element of codec C is read from the wire, as a tag type for
// overload selection: a length-delimited submessage, a group, or a scalar
// (which includes string and bytes).
struct message_element {};
struct group_element {};
struct scalar_element {};

template <class C>
using element_kind = typename std::conditional<
    (C::wire == wire_type::len) && (!is_string_codec<C>::value),
    message_element,
    typename std::conditional<C::wire == wire_type::sgroup, group_element,
                              scalar_element>::type>::type;

template <class C, class = void>
struct has_validated_read : std::false_type {};
template <class T, T (*Convert)(std::uint64_t) WOLAZ_NONALLOCATING,
          std::uint64_t (*ToWire)(T) WOLAZ_NONALLOCATING>
struct has_validated_read<codec::varint<T, Convert, ToWire>>
    : std::true_type {};
}  // namespace detail

template <class CodecOrValue>
class subrange;

template <class Codec>
class subrange_iterator final {
 public:
  using iterator_category = std::forward_iterator_tag;
  using value_type = typename Codec::value_type;
  using difference_type = std::ptrdiff_t;
  using pointer = const value_type*;
  using reference = const value_type&;

  subrange_iterator() noexcept WOLAZ_NONALLOCATING
      : outer_{},
        packed_{},
        field_{0U},
        depth_{0},
        value_(),
        in_packed_{false},
        validated_{false},
        done_{true},
        failed_{false} {}

  // The first element of `field` in `message`, a message at nesting depth
  // `depth`; or, if `at_end`, the end.
  subrange_iterator(const string_view message, const std::uint32_t field,
                    const std::int32_t depth, const bool at_end) noexcept
                        WOLAZ_NONALLOCATING
      : subrange_iterator(message, field, depth, at_end, false) {}

 private:
  template <class>
  friend class subrange;

  subrange_iterator(const string_view message, const std::uint32_t field,
                    const std::int32_t depth, const bool at_end,
                    const bool validated) noexcept WOLAZ_NONALLOCATING
      : outer_{message},
        packed_{},
        field_{field},
        depth_{depth},
        value_(),
        in_packed_{false},
        validated_{validated},
        done_{at_end},
        failed_{false} {
    if (!done_) {
      advance();
    }
  }

 public:
  reference operator*() const noexcept WOLAZ_NONALLOCATING { return value_; }
  pointer operator->() const noexcept WOLAZ_NONALLOCATING { return &value_; }

  subrange_iterator& operator++() noexcept WOLAZ_NONALLOCATING {
    advance();
    return *this;
  }
  subrange_iterator operator++(int) noexcept WOLAZ_NONALLOCATING {
    const subrange_iterator copy{*this};
    advance();
    return copy;
  }

  friend bool operator==(const subrange_iterator& a,
                         const subrange_iterator& b) noexcept
                             WOLAZ_NONALLOCATING {
    return (a.done_ || b.done_)
               ? (a.done_ == b.done_)
               : ((a.outer_.position() == b.outer_.position()) &&
                  (a.packed_.position() == b.packed_.position()));
  }
  friend bool operator!=(const subrange_iterator& a,
                         const subrange_iterator& b) noexcept
                             WOLAZ_NONALLOCATING {
    return !(a == b);
  }

  // True if the field data was malformed. Iteration stops at the first bad
  // element, so a caller that must distinguish "ended" from "gave up"
  // checks this after the loop.
  bool failed() const noexcept WOLAZ_NONALLOCATING { return failed_; }

 private:
  using packable = bool_constant<Codec::packable>;

  void advance() noexcept WOLAZ_NONALLOCATING;

  // Handles an occurrence of the field. Returns true once advance() is
  // finished, false to keep scanning.
  bool take(const field_tag tag) noexcept WOLAZ_NONALLOCATING;

  // The parts of advance() that only some codecs can compile, chosen by
  // overload: packed runs exist only for packable codecs, and each element
  // kind is read differently.
  bool resume_packed(std::true_type) noexcept WOLAZ_NONALLOCATING;
  bool resume_packed(std::false_type) noexcept
      WOLAZ_NONALLOCATING { return false; }
  enum class packed_start : std::uint8_t { not_packed, started, empty_run };
  packed_start start_packed(const wire_type wire, std::true_type) noexcept
      WOLAZ_NONALLOCATING;
  packed_start start_packed(const wire_type, std::false_type) noexcept
      WOLAZ_NONALLOCATING {
    return packed_start::not_packed;
  }
  void read_packed() noexcept WOLAZ_NONALLOCATING;
  void read_packed_checked() noexcept WOLAZ_NONALLOCATING;
  void read_packed_validated(std::true_type) noexcept WOLAZ_NONALLOCATING;
  void read_packed_validated(std::false_type) noexcept
      WOLAZ_NONALLOCATING {
    read_packed_checked();
  }
  void read_element(const field_tag, detail::message_element) noexcept
      WOLAZ_NONALLOCATING;
  void read_element(const field_tag tag, detail::group_element) noexcept
      WOLAZ_NONALLOCATING;
  void read_element(const field_tag, detail::scalar_element) noexcept
      WOLAZ_NONALLOCATING;
  void fail() noexcept WOLAZ_NONALLOCATING {
    failed_ = true;
    done_ = true;
  }

  cursor outer_;
  cursor packed_;
  std::uint32_t field_;
  std::int32_t depth_;
  value_type value_;
  bool in_packed_;
  bool validated_;
  bool done_;
  bool failed_;
};


// A lazy view of one decoding repeated field
//
// Similar to https://en.cppreference.com/cpp/ranges/subrange
//
// Provides `begin()` and `end()` forward-iterators for reading the repeated field.
//
// Holds only the enclosing message's bytes and a field number. Protobuf allows
// the elements of a repeated field to be interleaved with other fields, and a
// repeated field of a primitive numeric type (one that uses the VARINT, I32 or
// I64 wire type) to arrive packed, unpacked, or split across several packed
// records. Parsers must accept all of these, so the iterator scans the whole
// message, skipping other fields and descending into packed runs.
template <class CodecOrValue>
class subrange final {
 public:
  using codec_type = detail::resolve_codec_t<CodecOrValue>;
  using value_type = typename codec_type::value_type;
  using iterator = subrange_iterator<codec_type>;

  constexpr subrange() noexcept WOLAZ_NONALLOCATING
      : msg_{}, field_{0U}, depth_{0}, count_{}, validated_{false} {}

  // Field `field` of `message`, a message at nesting depth `depth`. The
  // whole message is scanned for the field's records, and size() counts them.
  subrange(const string_view message, const std::uint32_t field,
           const std::int32_t depth = 0) noexcept WOLAZ_NONALLOCATING
      : msg_{message}, field_{field}, depth_{depth}, count_{}, validated_{false} {}

  // As above, for a field whose records parse() has already found: only
  // `span` of the message is scanned, and size() is the span's element
  // count. This is what generated code uses.
  subrange(const string_view message, const std::uint32_t field,
           const std::int32_t depth, const field_span span) noexcept
               WOLAZ_NONALLOCATING
      : msg_{span.of(message)},
        field_{field},
        depth_{depth},
        count_{span.elements()},
        validated_{span.all_records_validated()} {}

  iterator begin() const noexcept WOLAZ_NONALLOCATING {
    return iterator{msg_, field_, depth_, msg_.empty(), validated_};
  }
  iterator end() const noexcept
      WOLAZ_NONALLOCATING { return iterator{msg_, field_, depth_, true}; }

  bool empty() const noexcept WOLAZ_NONALLOCATING {
    return count_.has_value() ? (*count_ == 0U) : (begin() == end());
  }

  // O(1) for a subrange from generated code. Otherwise it walks the field,
  // which is O(n) in the size of the message.
  std::size_t size() const noexcept WOLAZ_NONALLOCATING {
    return count_.has_value()
               ? *count_
               : static_cast<std::size_t>(std::distance(begin(), end()));
  }

  // The bytes the iterator scans: the field's span of the message, or the
  // whole message.
  string_view bytes() const noexcept WOLAZ_NONALLOCATING { return msg_; }

 private:
  string_view msg_;
  std::uint32_t field_;
  std::int32_t depth_;
  optional<std::size_t> count_;
  bool validated_;
};

template <class Codec>
void subrange_iterator<Codec>::advance() noexcept WOLAZ_NONALLOCATING {
  // Continue a packed run if one is in progress.
  bool finished{resume_packed(packable{})};
  while ((!finished) && (!done_)) {
    const field_tag tag{outer_.read_tag()};
    if (tag.status != tag_status::ok) {
      failed_ = (tag.status == tag_status::malformed);
      done_ = true;
    } else if (tag.field != field_) {
      if (!outer_.skip_field(tag, depth_)) {
        fail();
      }
    } else {
      finished = take(tag);
    }
  }
}

template <class Codec>
bool subrange_iterator<Codec>::take(const field_tag tag) noexcept
    WOLAZ_NONALLOCATING {
  bool finished{true};
  // A packable field arriving length-delimited is a packed run.
  const packed_start start{start_packed(tag.wire, packable{})};
  if (start == packed_start::empty_run) {
    finished = false;  // an empty run contributes no elements
  } else if (start == packed_start::started) {
    // The run's first element has been read.
  } else if (tag.wire != Codec::wire) {
    // A wire type this field cannot have: skipped, as parse() skips it.
    if (!outer_.skip_field(tag, depth_)) {
      fail();
    }
    finished = false;
  } else {
    read_element(tag, detail::element_kind<Codec>{});
  }
  return finished;
}

// Returns true if advance() is finished: either the next element of the run
// was read, or the run was malformed.
template <class Codec>
bool subrange_iterator<Codec>::resume_packed(std::true_type) noexcept
    WOLAZ_NONALLOCATING {
  bool finished{false};
  if (!in_packed_) {
    // No run in progress.
  } else if (!packed_.empty()) {
    read_packed();
    finished = true;
  } else {
    in_packed_ = false;
    packed_ = cursor{};
  }
  return finished;
}

template <class Codec>
typename subrange_iterator<Codec>::packed_start
subrange_iterator<Codec>::start_packed(const wire_type wire,
                                       std::true_type) noexcept
                                           WOLAZ_NONALLOCATING {
  packed_start start{packed_start::not_packed};
  if (wire == wire_type::len) {
    const optional<string_view> payload{outer_.read_len_delim()};
    if (!payload.has_value()) {
      fail();
      start = packed_start::started;
    } else if (payload->empty()) {
      start = packed_start::empty_run;
    } else {
      packed_ = cursor{*payload};
      in_packed_ = true;
      read_packed();
      start = packed_start::started;
    }
  }
  return start;
}

template <class Codec>
void subrange_iterator<Codec>::read_packed() noexcept WOLAZ_NONALLOCATING {
  if (validated_) {
    read_packed_validated(detail::has_validated_read<Codec>{});
  } else {
    read_packed_checked();
  }
}

template <class Codec>
void subrange_iterator<Codec>::read_packed_checked() noexcept
    WOLAZ_NONALLOCATING {
  const optional<value_type> v{Codec::read(packed_)};
  if (v.has_value()) {
    value_ = *v;
  } else {
    fail();
  }
}

template <class Codec>
void subrange_iterator<Codec>::read_packed_validated(std::true_type) noexcept
    WOLAZ_NONALLOCATING {
  value_ = detail::validated_access::read_value<Codec>(packed_);
}

// Repeated submessage: hand back the undecoded bytes.
template <class Codec>
void subrange_iterator<Codec>::read_element(
    const field_tag, detail::message_element) noexcept WOLAZ_NONALLOCATING {
  const optional<string_view> payload{outer_.read_len_delim()};
  if (payload.has_value()) {
    value_ = value_type{*payload, depth_ + 1};
  } else {
    fail();
  }
}

// Repeated group: the body runs to the matching end tag.
template <class Codec>
void subrange_iterator<Codec>::read_element(const field_tag tag,
                                            detail::group_element) noexcept
                                                WOLAZ_NONALLOCATING {
  const optional<string_view> payload{outer_.read_group(tag.field, depth_)};
  if (payload.has_value()) {
    value_ = value_type{*payload, depth_ + 1};
  } else {
    fail();
  }
}

template <class Codec>
void subrange_iterator<Codec>::read_element(
    const field_tag, detail::scalar_element) noexcept WOLAZ_NONALLOCATING {
  const optional<value_type> v{Codec::read(outer_)};
  if (v.has_value()) {
    value_ = *v;
  } else {
    fail();
  }
}

namespace detail {

template <class Void, class R, class F, class... Args>
struct invocable_r : std::false_type {};
template <class R, class F, class... Args>
struct invocable_r<void_t<decltype(std::declval<F>()(std::declval<Args>()...))>,
                   R, F, Args...>
    : bool_constant<std::is_void<R>::value ||
                    std::is_convertible<decltype(std::declval<F>()(
                                            std::declval<Args>()...)),
                                        R>::value> {};

// Whether `F` can be called with `Args` and its result converts to `R`, like
// C++17 std::is_invocable_r.
template <class R, class F, class... Args>
using is_invocable_r = invocable_r<void, R, F, Args...>;

// `Then::value` if `B`, else false, like C++17 std::conjunction: `Then` is
// only instantiated if `B` is true. A plain `B && Then::value` instantiates
// `Then` either way.
template <bool B, class Then>
struct and_then : std::false_type {};
template <class Then>
struct and_then<true, Then> : bool_constant<Then::value> {};

}  // namespace detail

// Wolaz C++14 function_ref
//
// Similar to https://en.cppreference.com/cpp/utility/functional/function_ref
//
// A non-owning, type-erased reference to a callable, like C++26
// std::function_ref. It holds a pointer to the callable and a pointer to a
// function that calls it, so it never allocates, and it is trivially
// copyable whatever it refers to.
//
// It does not keep the callable alive. One made from a temporary, such as a
// lambda written as an argument, is valid until the end of the full
// expression that created the temporary. The callable is called as const, so
// a `mutable` lambda is not accepted.
template <class Signature>
class function_ref;

// Wolaz C++14 function_ref
//
// Similar to https://en.cppreference.com/cpp/utility/functional/function_ref
//
// A non-owning, type-erased reference to a callable, like C++26
// std::function_ref. It holds a pointer to the callable and a pointer to a
// function that calls it, so it never allocates, and it is trivially
// copyable whatever it refers to.
//
// It does not keep the callable alive. One made from a temporary, such as a
// lambda written as an argument, is valid until the end of the full
// expression that created the temporary. The callable is called as const, so
// a `mutable` lambda is not accepted.
template <class R, class... Args>
class function_ref<R(Args...)> final {
 public:
  // Refers to the callable object `f`, which must outlive this function_ref.
  //
  // Whether `f` is callable is checked only once it is known not to be a
  // function_ref itself: when this constructor is considered for copying a
  // function_ref whose result type is still incomplete, such as a struct
  // holding a function_ref that returns the struct, the check would ask
  // whether that incomplete type converts to itself.
  template <class F,
            class = typename std::enable_if<detail::and_then<
                (!std::is_same<F, function_ref>::value) &&
                    (!std::is_function<F>::value) &&
                    (!std::is_pointer<F>::value),
                detail::is_invocable_r<R, const F&, Args...>>::value>::type>
  function_ref(const F& f) noexcept
      : object_{std::addressof(f)},
        function_{nullptr},
        call_{&call_object<F>} {}

  // Refers to the function `f`, which must not be null.
  function_ref(R (*const f)(Args...)) noexcept
      : object_{nullptr}, function_{f}, call_{&call_function} {}

  R operator()(Args... args) const {
    return call_(object_, function_, std::forward<Args>(args)...);
  }

 private:
  using function_pointer = R (*)(Args...);
  using caller = R (*)(const void*, function_pointer, Args...);

  template <class F>
  static R call_object(const void* const object, const function_pointer,
                       Args... args) {
    // Recovering the callable's type from the stored pointer is a cast from
    // `const void*` (deviation from M5-2-8).
    return (*static_cast<const F*>(object))(std::forward<Args>(args)...);
  }
  static R call_function(const void* const, const function_pointer f,
                         Args... args) {
    return f(std::forward<Args>(args)...);
  }

  const void* object_;
  function_pointer function_;
  caller call_;
};

namespace detail {

template <class Range>
using range_iterator_t = decltype(std::begin(std::declval<const Range&>()));
template <class Range>
using range_value_t =
    typename std::iterator_traits<range_iterator_t<Range>>::value_type;

// U, for T = wolaz::optional<U>.
template <class T>
struct optional_value_type;
template <class U>
struct optional_value_type<optional<U>> {
  using type = U;
};

}  // namespace detail

// An input iterator: each dereference refers to a result held in the
// iterator itself.
template <class InputIterator, class Output>
class filter_transform_iterator final {
 public:
  using iterator_category = std::input_iterator_tag;
  using value_type = Output;
  using difference_type = std::ptrdiff_t;
  using pointer = const Output*;
  using reference = const Output&;
  using function_type = function_ref<optional<Output>(
      const typename std::iterator_traits<InputIterator>::value_type&)>;

  // At the first element of [pos, last) whose result is not empty, or at
  // `last`.
  filter_transform_iterator(const InputIterator pos, const InputIterator last,
                            const function_type f)
      : pos_{pos}, end_{last}, f_{f}, current_() {
    find_result();
  }

  reference operator*() const noexcept { return *current_; }
  pointer operator->() const noexcept { return &*current_; }

  filter_transform_iterator& operator++() {
    ++pos_;
    find_result();
    return *this;
  }
  filter_transform_iterator operator++(int) {
    const filter_transform_iterator copy{*this};
    ++(*this);
    return copy;
  }

  friend bool operator==(const filter_transform_iterator& a,
                         const filter_transform_iterator& b) noexcept {
    return a.pos_ == b.pos_;
  }
  friend bool operator!=(const filter_transform_iterator& a,
                         const filter_transform_iterator& b) noexcept {
    return !(a == b);
  }

 private:
  // Advances to the first element, from the current one, whose result is not
  // empty.
  void find_result() {
    bool found{false};
    while ((!found) && (pos_ != end_)) {
      current_ = f_(*pos_);
      found = current_.has_value();
      if (!found) {
        ++pos_;
      }
    }
  }

  InputIterator pos_;
  InputIterator end_;
  function_type f_;
  optional<Output> current_;
};

// A non-owning borrowed view of a range, with each element passed through a function
// that returns a `wolaz::optional<Output>`: an element whose result is empty
// is skipped, and the others yield the result's value. Elements are
// transformed one at a time, as the view is iterated, so nothing is
// allocated or stored beyond the current result.
//
// The view refers to its input range and its function; it owns neither. Both
// must outlive it, which holds when the view is made and used within one
// full expression, such as an argument to an encoder.
//
// Make a filter_transform_view with the filter_transform() function, which deduces `Output` from the
// function's result type.
template <class RangeInput, class Output>
class filter_transform_view final {
 public:
  using iterator =
      filter_transform_iterator<detail::range_iterator_t<RangeInput>, Output>;
  using function_type = typename iterator::function_type;

  filter_transform_view(const RangeInput& input, const function_type f) noexcept
      : input_{std::addressof(input)}, f_{f} {}

  iterator begin() const {
    return iterator{std::begin(*input_), std::end(*input_), f_};
  }
  iterator end() const {
    return iterator{std::end(*input_), std::end(*input_), f_};
  }

 private:
  const RangeInput* input_;
  function_type f_;
};

// A filter_transform_view of `input` through `f`, where `f` takes a const
// reference to an element of `input` and returns a `wolaz::optional<Output>`.
template <class RangeInput, class F,
          class Output = typename detail::optional_value_type<
              typename std::decay<decltype(std::declval<const F&>()(
                  std::declval<const detail::range_value_t<RangeInput>&>()))>::
                  type>::type>
filter_transform_view<RangeInput, Output> filter_transform(
    const RangeInput& input, const F& f) noexcept {
  return filter_transform_view<RangeInput, Output>{input, f};
}

// Decoding entry points
//
// Decodes and validates one message. Submessages are not decoded: see
// lazy::get().

// As decode(), for a message at nesting depth `depth`, counted towards
// max_recursion_depth. lazy::get() passes the right depth itself; this is
// for decoding the bodies lazy::for_each_occurrence() hands out, at the
// lazy's depth().
template <class M>
expected<M> internal_decode(const span<const char> bytes,
                            const std::int32_t depth) noexcept
                                WOLAZ_NONALLOCATING {
  return parse(type_tag<M>{}, string_view{bytes.data(), bytes.size()},
               depth);
}

// Decodes a top-level message, at depth 0, from `bytes`.
template <class M>
expected<M> decode(const span<const char> bytes) noexcept WOLAZ_NONALLOCATING {
  return internal_decode<M>(bytes, 0);
}

// Encoding entry points
//
// Encodes one message into `buffer`: calls `fill` with an encoder `E` for
// it, such as `ns::encode::RoadSection`, and returns the number of bytes
// written. They are always at the start of `buffer`. Fails with
// err::buffer_full if the buffer is too small.

// As encode(), with the LEN prefix guesses for E's fields, and for its
// submessages' fields, in `context`. A caller that encodes many similar
// messages can keep one context for all of them, so that each is guessed
// from the last.
template <class M>
expected<std::size_t> internal_encode(const span<char> buffer,
                                      typename M::encoder_context& context,
                                      const function_ref<void(M&)> fill) {
  writer out{buffer.data(), buffer.size()};
  M message{out, context};
  fill(message);
  return out.failed() ? expected<std::size_t>{err::buffer_full}
                      : expected<std::size_t>{out.size()};
}

// Encode a message to the buffer.
// If encoding succeeds, returns the number of bytes written, which are at the
// start of the buffer.
// If encoding fails, returns the reason for failure.
template <class M>
expected<std::size_t> encode(const span<char> buffer,
                             const function_ref<void(M&)> fill) {
  // Create a fresh encoder context.
  typename M::encoder_context context{};
  return internal_encode<M>(buffer, context, fill);
}

}  // namespace wolaz

#endif  // WOLAZ_HPP
