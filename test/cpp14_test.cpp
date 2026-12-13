// Builds the runtime and generated code as C++14, and decodes with them.
//
// The other tests use stock protobuf to produce their input, and protobuf and
// abseil require C++17, so they cannot check that wolaz itself stays within
// C++14. This test does not use stock protobuf: its input is written out by
// hand. It is compiled with -std=c++14 -pedantic-errors.
//
// The conformance messages' generated headers are included as well. They are
// the largest generated code in the repository, and cover every field type.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <type_traits>
#include <vector>

#include <wolaz.hpp>

#include "google/protobuf/test_messages_proto2.wolaz.hpp"
#include "google/protobuf/test_messages_proto3.wolaz.hpp"
#include "test/example.wolaz.hpp"
#include "test/road_testwork.wolaz.hpp"
#include "test/utf8.wolaz.hpp"
#include "test/utf8_proto2.wolaz.hpp"

#if __cplusplus != 201402L
#error "this test must be compiled as C++14"
#endif

namespace {

// road_testwork.proto's package, for decode::RoadSection and encode::RoadSection.
using namespace ::road_testwork;

int failures = 0;

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,      \
                   __LINE__, #cond);                                   \
      ++failures;                                                      \
    }                                                                  \
  } while (0)

namespace wex = wolaz::example::decode;

// The error constants are constant-initialized, so other translation units'
// static initializers can use them.
static_assert(wolaz::err::truncated.size() == 15U, "err is constexpr");

// A decoded message is a fixed-size, trivially copyable aggregate.
static_assert(std::is_trivially_copyable<decode::RoadSection>::value,
              "decoded messages are trivially copyable");
static_assert(std::is_trivially_copyable<wolaz::optional<std::int64_t>>::value,
              "optional of a trivial type is trivially copyable");

void test_road_testwork() {
  // The same bytes road_testwork_decode checks stock protobuf's encoder against.
  const char bytes[] =
      "\x0a\x02" "A1"
      "\x12\x08" "\x08\x07" "\x1a\x04" "\x0a\x02" "T1"
      "\x12\x07" "\x08\x08" "\x12\x03" "\x0a\x01\x04";
  auto section = wolaz::decode<decode::RoadSection>(
      wolaz::string_view(bytes, sizeof bytes - 1));
  CHECK(section.has_value());
  if (!section) return;
  CHECK(section->name.has_value() && *section->name == "A1");

  std::vector<std::uint64_t> ids;
  std::vector<std::string> stops;
  std::vector<std::uint64_t> lanes_next;
  for (const auto& e : section->parts) {
    auto part = e.get();
    CHECK(part.has_value());
    if (!part) continue;
    ids.push_back(part->id.value_or(0));
    switch (part->part_case) {
      case decode::RoadPart::part::stop: {
        auto stop = part->stop.get();
        CHECK(stop.has_value());
        if (stop) stops.emplace_back(stop->name.value_or(""));
        break;
      }
      case decode::RoadPart::part::lane: {
        auto lane = part->lane.get();
        CHECK(lane.has_value());
        if (lane)
          for (std::uint64_t a : lane->lanes_next) lanes_next.push_back(a);
        break;
      }
      case decode::RoadPart::part::NOT_SET:
        CHECK(false);
        break;
    }
  }
  CHECK((ids == std::vector<std::uint64_t>{7, 8}));
  CHECK((stops == std::vector<std::string>{"T1"}));
  CHECK((lanes_next == std::vector<std::uint64_t>{4}));
}

void test_example() {
  const char bytes[] =
      "\x08\x00"                                // explicit_zero: 0
      "\x1a\x07" "\x08\x2a" "\x12\x03\x01\x02\x03"  // nested {42, [1, 2, 3]}
      "\x28\x02"                                // colour: COLOUR_GREEN
      "\x4a\x05" "\x0a\x01" "a" "\x10\x01"      // counts {"a": 1}
      "\x5a\x02" "ab";                          // choice_string: "ab"
  auto msg = wolaz::decode<wex::Coverage>(
      wolaz::string_view(bytes, sizeof bytes - 1));
  CHECK(msg.has_value());
  if (!msg) return;

  // Explicit presence: a zero that was sent is distinguishable from absence.
  CHECK(msg->explicit_zero.has_value() && *msg->explicit_zero == 0);
  CHECK(!msg->implicit_zero.has_value());

  auto nested = msg->nested.get();
  CHECK(nested.has_value());
  if (nested) {
    CHECK(nested->value.value_or(-1) == 42);
    std::vector<std::int32_t> numbers;
    for (std::int32_t n : nested->numbers) numbers.push_back(n);
    CHECK((numbers == std::vector<std::int32_t>{1, 2, 3}));
  }

  CHECK(msg->colour.has_value() && *msg->colour == wex::Colour::COLOUR_GREEN);

  int entries = 0;
  for (const auto& e : msg->counts) {
    auto entry = e.get();
    CHECK(entry.has_value());
    if (!entry) continue;
    ++entries;
    CHECK(entry->key.value_or("") == "a");
    CHECK(entry->value.value_or(0) == 1);
  }
  CHECK(entries == 1);

  CHECK(msg->choice_case == wex::Coverage::choice::choice_string);
  CHECK(msg->choice_string.has_value() && *msg->choice_string == "ab");

  // Malformed input is reported, with a message.
  auto bad = wolaz::decode<wex::Coverage>(wolaz::string_view("\x1a\x05" "ab", 4));
  CHECK(!bad);
  if (!bad) CHECK(bad.error() == wolaz::err::bad_length);
}

// parse() records where each repeated field's records are, so the subrange
// holds only that span of the message and knows its size.
void test_repeated_field_span() {
  using decode::RoadSection;

  // name, then two (empty) parts: the span is just the parts.
  {
    const char bytes[] = "\x0a\x02" "A1" "\x12\x00" "\x12\x00";
    const wolaz::string_view input(bytes, 8);
    auto f = wolaz::decode<RoadSection>(input);
    CHECK(f.has_value());
    if (f) {
      CHECK(f->parts.bytes() == input.substr(4U, 4U));
      CHECK(f->parts.bytes().begin() == input.begin() + 4);
      CHECK(f->parts.size() == 2U);
      CHECK(!f->parts.empty());
      CHECK(std::distance(f->parts.begin(), f->parts.end()) == 2);
    }
  }
  // part, name, part: interleaved, so the span includes the name,
  // which the iterator skips.
  {
    const char bytes[] = "\x12\x00" "\x0a\x02" "A1" "\x12\x00";
    const wolaz::string_view input(bytes, 8);
    auto f = wolaz::decode<RoadSection>(input);
    CHECK(f.has_value());
    if (f) {
      CHECK(f->parts.bytes() == input);
      CHECK(f->parts.size() == 2U);
      CHECK(std::distance(f->parts.begin(), f->parts.end()) == 2);
      CHECK(f->name.has_value() && *f->name == "A1");
    }
  }
  // No parts: an empty span.
  {
    const char bytes[] = "\x0a\x02" "A1";
    auto f = wolaz::decode<RoadSection>(wolaz::string_view(bytes, 4));
    CHECK(f.has_value());
    if (f) {
      CHECK(f->parts.bytes().empty());
      CHECK(f->parts.size() == 0U);
      CHECK(f->parts.empty());
      CHECK(f->parts.begin() == f->parts.end());
    }
  }
}

void test_repeated_scalar_count() {
  // lanes_next (field 1) as packed [1, 2], unpacked 3, then a record with a
  // wire type the field cannot have (I32), an empty packed run, and packed
  // [4]. The I32 record is skipped by parse() and the iterator alike.
  const char bytes[] =
      "\x0a\x02\x01\x02"
      "\x08\x03"
      "\x0d\x00\x00\x00\x00"
      "\x0a\x00"
      "\x0a\x01\x04";
  auto lane = wolaz::decode<decode::RoadLane>(wolaz::string_view(bytes, 16));
  CHECK(lane.has_value());
  if (!lane) return;
  CHECK(lane->lanes_next.size() == 4U);
  std::vector<std::uint64_t> got;
  auto it = lane->lanes_next.begin();
  for (; it != lane->lanes_next.end(); ++it) got.push_back(*it);
  CHECK((got == std::vector<std::uint64_t>{1, 2, 3, 4}));
  CHECK(!it.failed());
  // The count parse() recorded is what iterating finds.
  CHECK(got.size() == lane->lanes_next.size());
}

// A singular message field that occurs once needs no walk to find its
// occurrences; one that occurs more than once is given their span.
void test_singular_message_occurrences() {
  using decode::RoadPart;
  using decode::RoadStop;
  const auto names_of = [](const wolaz::lazy<RoadStop>& stop) {
    std::string names;
    stop.for_each_occurrence([&](wolaz::string_view body) {
      auto t = wolaz::internal_decode<RoadStop>(body, stop.depth());
      CHECK(t.has_value());
      if (t && t->name) names += std::string(*t->name);
      return true;
    });
    return names;
  };

  // Once.
  {
    const char bytes[] = "\x1a\x04" "\x0a\x02" "T1";
    auto e = wolaz::decode<RoadPart>(wolaz::string_view(bytes, 6));
    CHECK(e.has_value());
    if (e) {
      CHECK(e->stop.bytes() == wolaz::string_view("\x0a\x02" "T1", 4));
      CHECK(names_of(e->stop) == "T1");
    }
  }
  // Twice, with other records between: an id, and field 3 again with a
  // wire type it cannot have, which both walks skip.
  {
    const char bytes[] =
        "\x1a\x04" "\x0a\x02" "T1"
        "\x08\x07"
        "\x18\x01"
        "\x1a\x04" "\x0a\x02" "T2";
    auto e = wolaz::decode<RoadPart>(wolaz::string_view(bytes, 16));
    CHECK(e.has_value());
    if (e) {
      CHECK(e->id.value_or(0) == 7U);
      // get() is the final occurrence; for_each_occurrence sees both, in
      // wire order.
      auto last = e->stop.get();
      CHECK(last.has_value() && last->name && *last->name == "T2");
      CHECK(names_of(e->stop) == "T1T2");

      // Stopping early.
      int calls = 0;
      const bool finished = e->stop.for_each_occurrence(
          [&](wolaz::string_view) { return ++calls < 1; });
      CHECK(!finished);
      CHECK(calls == 1);
    }
  }
}

// A submessage is validated when it is decoded, not with its parent.
void test_submessage_validated_by_get() {
  // RoadSection { parts { stop { name: <claims 5 bytes, has none> } } }
  const char bytes[] = "\x12\x04" "\x1a\x02" "\x0a\x05";
  auto section =
      wolaz::decode<decode::RoadSection>(wolaz::string_view(bytes, 6));
  CHECK(section.has_value());
  if (!section) return;
  for (const wolaz::lazy<decode::RoadPart>& e : section->parts) {
    auto part = e.get();
    CHECK(part.has_value());
    if (!part) continue;
    auto stop = part->stop.get();
    CHECK(!stop.has_value());
    CHECK(stop.error() == wolaz::err::bad_length);
  }
}

int add_one(int x) { return x + 1; }

// A message-like type that refers to a producer of its own type, as the
// encoder design in DEVELOPMENT.md needs: function_ref<R()> is usable while R
// is still incomplete.
struct Recursive {
  int value;
  wolaz::function_ref<Recursive(int)> next;
};

Recursive countdown(int x) { return Recursive{x - 1, &countdown}; }

// The number of elements in a range.
template <class Range>
std::ptrdiff_t count_elements(const Range& range) {
  return std::distance(range.begin(), range.end());
}

void test_function_ref() {
  static_assert(std::is_trivially_copyable<wolaz::function_ref<int(int)>>::value,
                "function_ref is trivially copyable");
  static_assert(sizeof(Recursive) > 0U, "function_ref of an incomplete type");

  // A lambda with captures, called with arguments.
  int offset = 10;  // not const, so that the lambda really captures it
  const auto add_offset = [&offset](int x) { return x + offset; };
  const wolaz::function_ref<int(int)> f(add_offset);
  CHECK(f(1) == 11);

  // A copy refers to the same callable.
  const wolaz::function_ref<int(int)> g = f;
  CHECK(g(2) == 12);

  // A function, by name and by pointer.
  const wolaz::function_ref<int(int)> by_name(add_one);
  const wolaz::function_ref<int(int)> by_pointer(&add_one);
  CHECK(by_name(1) == 2);
  CHECK(by_pointer(2) == 3);

  // Reassignment refers to the new callable.
  wolaz::function_ref<int(int)> h(add_offset);
  h = by_name;
  CHECK(h(5) == 6);

  // void result, and a reference argument the callable writes through.
  int total = 0;
  const auto accumulate = [&total](int x) { total += x; };
  const wolaz::function_ref<void(int)> sink(accumulate);
  sink(3);
  sink(4);
  CHECK(total == 7);
  const auto bump = [](int& x) { ++x; };
  const wolaz::function_ref<void(int&)> bumper(bump);
  int n = 1;
  bumper(n);
  CHECK(n == 2);

  // The result converts to the declared return type.
  const auto small = [](int x) { return static_cast<short>(x * 2); };
  const wolaz::function_ref<long(int)> widened(small);
  CHECK(widened(21) == 42L);

  // A temporary lambda, used within the full expression that made it.
  CHECK(wolaz::function_ref<int(int)>([](int x) { return x * 3; })(5) == 15);

  // Only callables with a compatible signature convert.
  static_assert(
      !std::is_convertible<int, wolaz::function_ref<int(int)>>::value,
      "not from a non-callable");
  static_assert(!std::is_convertible<decltype(add_offset),
                                     wolaz::function_ref<int(const char*)>>::value,
                "not from a callable with the wrong parameters");

  // A producer of its own type.
  const Recursive r{3, &countdown};
  const Recursive r2 = r.next(r.value);
  CHECK(r2.value == 2);
  CHECK(r2.next(r2.value).value == 1);
}

void test_filter_transform_view() {
  const std::vector<int> numbers{1, 2, 3, 4, 5, 6};
  // Keep the even numbers, times ten.
  const auto even_times_ten = [](const int& x) {
    return (x % 2 == 0) ? wolaz::optional<int>{x * 10} : wolaz::optional<int>{};
  };
  const auto view = wolaz::filter_transform(numbers, even_times_ten);
  static_assert(
      std::is_same<decltype(view),
                   const wolaz::filter_transform_view<std::vector<int>, int>>::value,
      "Output is deduced from the function's optional result");

  std::vector<int> got;
  for (const int x : view) got.push_back(x);
  CHECK((got == std::vector<int>{20, 40, 60}));

  // Iterating again gives the same elements.
  CHECK(std::distance(view.begin(), view.end()) == 3);

  // Everything filtered out, and an empty input: begin() == end().
  const auto none = [](const int&) { return wolaz::optional<int>{}; };
  const auto empty_view = wolaz::filter_transform(numbers, none);
  CHECK(empty_view.begin() == empty_view.end());
  const std::vector<int> no_numbers;
  const auto empty_input =
      wolaz::filter_transform(no_numbers, even_times_ten);
  CHECK(empty_input.begin() == empty_input.end());

  // A C array in, a different type out, used through operator->.
  const char* const words[] = {"lane", "", "stop"};
  const auto non_empty = [](const char* const& w) {
    return (w[0] != '\0') ? wolaz::optional<std::string>{std::string(w)}
                          : wolaz::optional<std::string>{};
  };
  const auto strings = wolaz::filter_transform(words, non_empty);
  auto it = strings.begin();
  CHECK(it != strings.end() && it->size() == 4U && *it == "lane");
  ++it;
  CHECK(it != strings.end() && *it == "stop");
  it++;
  CHECK(it == strings.end());

  // Made and used within one full expression, with a temporary lambda, as an
  // argument to an encoder would be.
  CHECK(count_elements(wolaz::filter_transform(
            numbers, [](const int& x) {
              return (x > 4) ? wolaz::optional<int>{x} : wolaz::optional<int>{};
            })) == 2);
}

// Whether a `string` field must be valid UTF-8 depends on the syntax: proto3
// always validates, proto2 never does, and editions follow
// features.utf8_validation.
void test_utf8_validation() {
  // Not valid UTF-8: 0xA0 cannot start a sequence.
  const std::string bad("\xA0\xB0\xC0\xD0", 4);

  // proto3: RoadStop.name (field 1) is rejected.
  {
    const std::string bytes = "\x0a\x04" + bad;
    auto stop = wolaz::decode<decode::RoadStop>(bytes);
    CHECK(!stop.has_value());
    CHECK(stop.error() == wolaz::err::invalid_utf8);
  }

  // Editions: `checked` (field 1) has the default, VERIFY.
  {
    const std::string bytes = "\x0a\x04" + bad;
    auto e = wolaz::decode<wolaz::utf8::decode::Editions>(bytes);
    CHECK(!e.has_value());
    CHECK(e.error() == wolaz::err::invalid_utf8);
  }
  // Editions: `unchecked` (2) and `unchecked_list` (3) are NONE, so they
  // decode, and the bytes come back unchanged.
  {
    const std::string bytes =
        "\x12\x04" + bad + "\x1a\x04" + bad + "\x1a\x04" + bad;
    auto e = wolaz::decode<wolaz::utf8::decode::Editions>(bytes);
    CHECK(e.has_value());
    if (e) {
      CHECK(e->unchecked.has_value() && *e->unchecked == bad);
      CHECK(e->unchecked_list.size() == 2U);
      for (const wolaz::string_view s : e->unchecked_list) CHECK(s == bad);
    }
  }

  // proto2: no string field is validated, including map keys and values.
  {
    const std::string bytes = "\x0a\x04" + bad +                    // name
                              "\x12\x04" + bad +                    // names
                              "\x1a\x0c" "\x0a\x04" + bad +         // attributes
                              "\x12\x04" + bad;                     //   {bad: bad}
    auto m = wolaz::decode<wolaz::utf8::decode::Proto2>(bytes);
    CHECK(m.has_value());
    if (m) {
      CHECK(m->name.has_value() && *m->name == bad);
      CHECK(m->names.size() == 1U);
      for (const wolaz::string_view s : m->names) CHECK(s == bad);
      CHECK(m->attributes.size() == 1U);
      for (const auto& entry : m->attributes) {
        auto kv = entry.get();
        CHECK(kv.has_value());
        if (kv) {
          CHECK(kv->key.has_value() && *kv->key == bad);
          CHECK(kv->value.has_value() && *kv->value == bad);
        }
      }
    }
  }
}

// The generated encoders, as C++14: the same bytes test_road_testwork
// decodes.
void test_encode_road_testwork() {
  const char expected[] =
      "\x0a\x02" "A1"
      "\x12\x08" "\x08\x07" "\x1a\x04" "\x0a\x02" "T1"
      "\x12\x07" "\x08\x08" "\x12\x03" "\x0a\x01\x04";
  char buffer[64] = {};
  const wolaz::expected<std::size_t> size =
      wolaz::encode<encode::RoadSection>(
          buffer,
          [](encode::RoadSection& section) {
            section.name("A1");
            section.parts_add([](encode::RoadPart& e) {
              e.id(7);
              e.stop([](encode::RoadStop& s) { s.name("T1"); });
            });
            section.parts_add([](encode::RoadPart& e) {
              e.id(8);
              e.lane([](encode::RoadLane& l) { l.lanes_next({4}); });
            });
          });
  CHECK(size.has_value());
  if (size) {
    CHECK(wolaz::string_view(buffer, *size) ==
          wolaz::string_view(expected, sizeof expected - 1));
    // And the bytes written decode.
    auto section = wolaz::decode<decode::RoadSection>(
        wolaz::span<const char>(buffer, *size));
    CHECK(section.has_value() && section->parts.size() == 2U);
  }
}

void test_span() {
  // From a C array: all of it.
  char array[8] = {};
  const wolaz::span<char> a(array);
  CHECK(a.data() == array && a.size() == 8U && !a.empty());

  // From a container with data() and size(), and from (pointer, size).
  std::vector<char> v(3, 'x');
  const wolaz::span<char> b(v);
  CHECK(b.data() == v.data() && b.size() == 3U);
  const wolaz::span<char> c(array, 2U);
  CHECK(c.size() == 2U);

  // Mutable elements convert to const ones, not the other way.
  const wolaz::span<const char> d(b);
  CHECK(d.data() == v.data() && d.size() == 3U);
  const std::vector<char>& cv = v;
  const wolaz::span<const char> e(cv);
  CHECK(e.size() == 3U);
  static_assert(!std::is_convertible<const std::vector<char>&,
                                     wolaz::span<char>>::value,
                "a const container does not give a span of mutable chars");
  static_assert(!std::is_convertible<wolaz::span<const char>,
                                     wolaz::span<char>>::value,
                "const chars do not become mutable");

  // A string_view is a span of const chars.
  const wolaz::string_view sv("abc");
  const wolaz::span<const char> f(sv);
  CHECK(f.data() == sv.data() && f.size() == 3U);

  // A default span is empty.
  const wolaz::span<const char> none;
  CHECK(none.empty() && none.size() == 0U);
}

void test_span_iteration() {
  char array[4] = {'a', 'b', 'c', 'd'};
  const wolaz::span<char> s(array);
  CHECK(s.begin() == array);
  CHECK(s.end() == array + 4);
  CHECK(std::distance(s.begin(), s.end()) == 4);

  // range-for, reading
  std::string copy;
  for (char c : s) copy += c;
  CHECK(copy == "abcd");

  // range-for, writing through a span of mutable chars
  for (char& c : s) c = static_cast<char>(c - 'a' + 'A');
  CHECK(std::string(array, 4) == "ABCD");

  // The standard algorithms.
  CHECK(std::find(s.begin(), s.end(), 'C') == array + 2);
  CHECK(std::count(s.begin(), s.end(), 'Z') == 0);
  std::fill(s.begin(), s.begin() + 2, 'x');
  CHECK(std::string(array, 4) == "xxCD");

  // A span of const chars iterates as const.
  const wolaz::span<const char> cs(s);
  static_assert(std::is_same<decltype(*cs.begin()), const char&>::value,
                "span<const char> iterates over const chars");
  CHECK(std::string(cs.begin(), cs.end()) == "xxCD");

  // Part of a buffer, and an empty span.
  const wolaz::span<char> part(array + 1, 2U);
  CHECK(std::string(part.begin(), part.end()) == "xC");
  const wolaz::span<char> none;
  CHECK(none.begin() == none.end());
  int iterations = 0;
  for (char c : none) {
    static_cast<void>(c);
    ++iterations;
  }
  CHECK(iterations == 0);

  // Usable in constant expressions.
  static constexpr char k[3] = {'x', 'y', 'z'};
  constexpr wolaz::span<const char> ks(k);
  static_assert(ks.end() - ks.begin() == 3, "begin() and end() are constexpr");
}

void test_optional() {
  wolaz::optional<int> none;
  CHECK(!none.has_value());
  CHECK(none.value_or(7) == 7);

  wolaz::optional<int> some{3};
  CHECK(some && *some == 3);

  // Implicit construction from a fundamental type: initialization,
  // assignment, and an argument.
  wolaz::optional<int> implicit = 4;
  CHECK(implicit.has_value() && *implicit == 4);
  implicit = 5;
  CHECK(implicit.has_value() && *implicit == 5);
  const auto twice = [](const wolaz::optional<int> x) {
    return x.has_value() ? *x * 2 : -1;
  };
  CHECK(twice(6) == 12);
  wolaz::optional<bool> flag = false;
  CHECK(flag.has_value() && !*flag);
  static_assert(std::is_convertible<int, wolaz::optional<int>>::value,
                "optional<int> converts implicitly from int");

  // value(): the value, and for an empty optional the default T.
  CHECK(some.value() == 3);
  wolaz::optional<int> changed = some;
  changed.value() = 8;
  CHECK(*changed == 8 && *some == 3);
  const wolaz::optional<int> empty;
  CHECK(empty.value() == 0);
  const wolaz::optional<std::string> no_string;
  CHECK(no_string.value().empty());
  constexpr wolaz::optional<int> k = 9;
  static_assert(k.value() == 9, "value() is constexpr");

  none = some;
  CHECK(none.has_value() && *none == 3);
  none = wolaz::nullopt;
  CHECK(!none);

  // A type with a non-trivial destructor and copy is managed correctly.
  wolaz::optional<std::vector<int>> v;
  v.emplace(3, 1);
  CHECK(v->size() == 3);
  wolaz::optional<std::vector<int>> copy = v;
  v.reset();
  CHECK(!v && copy && copy->size() == 3);
}

void test_string_view() {
  const wolaz::string_view a("abc");
  CHECK(a.size() == 3);
  CHECK(a == "abc");
  CHECK(a != "abd");
  CHECK(wolaz::string_view() == "");
  const std::string s(a);
  CHECK(s == "abc");
  CHECK(wolaz::string_view(s) == a);
}

void test_string_view_iteration() {
  const wolaz::string_view a("abc");
  CHECK(a.length() == 3U);
  CHECK(a.length() == a.size());
  CHECK(a.begin() == a.data());
  CHECK(a.end() - a.begin() == 3);
  CHECK(std::distance(a.begin(), a.end()) == 3);

  // range-for
  std::string copy;
  for (char c : a) copy += c;
  CHECK(copy == "abc");

  // The standard algorithms, and building a std::string from the range.
  CHECK(std::string(a.begin(), a.end()) == "abc");
  CHECK(std::find(a.begin(), a.end(), 'b') == a.begin() + 1);
  CHECK(std::find(a.begin(), a.end(), 'z') == a.end());
  CHECK(std::count(a.begin(), a.end(), 'c') == 1);

  // A view of part of a buffer iterates over just that part.
  const char buffer[] = "xyzabc";
  const wolaz::string_view tail(buffer + 3, 3);
  CHECK(tail.begin() == buffer + 3);
  CHECK(std::string(tail.begin(), tail.end()) == "abc");
  CHECK(tail.substr(1U, 2U).length() == 2U);
  CHECK(*tail.substr(1U, 2U).begin() == 'b');

  // Empty views, default-constructed or not, have begin() == end().
  const wolaz::string_view none;
  CHECK(none.length() == 0U);
  CHECK(none.begin() == none.end());
  int iterations = 0;
  for (char c : none) {
    static_cast<void>(c);
    ++iterations;
  }
  CHECK(iterations == 0);
  const wolaz::string_view empty_literal("");
  CHECK(empty_literal.begin() == empty_literal.end());

  // Usable in constant expressions.
  constexpr wolaz::string_view k("hello");
  static_assert(k.length() == 5U, "length() is constexpr");
  static_assert(k.end() - k.begin() == 5, "begin() and end() are constexpr");
  static_assert(*k.begin() == 'h', "begin() points at the first char");
}

}  // namespace

int main() {
  test_road_testwork();
  test_example();
  test_submessage_validated_by_get();
  test_repeated_field_span();
  test_repeated_scalar_count();
  test_singular_message_occurrences();
  test_function_ref();
  test_filter_transform_view();
  test_utf8_validation();
  test_encode_road_testwork();
  test_span();
  test_span_iteration();
  test_optional();
  test_string_view();
  test_string_view_iteration();
  if (failures != 0) {
    std::fprintf(stderr, "\n%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all C++14 tests passed\n");
  return 0;
}
