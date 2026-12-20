// Encode tests for test/road_testwork.proto.
//
// wolaz encodes; the result is checked against the same hand-assembled bytes
// road_testwork_decode.cpp checks stock protobuf's encoder against, then
// decoded by stock protobuf.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <wolaz.hpp>

#include "test/road_testwork.pb.h"     // stock protobuf: road_testwork::RoadSection, ...
#include "test/road_testwork.wolaz.hpp"  // wolaz: road_testwork::encode::RoadSection, ...

namespace {

// road_testwork.proto's package, for RoadSection (stock), encode::RoadSection (wolaz).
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

// The message every test builds:
//
//   RoadSection {
//     name: "A1"
//     parts { id: 7  stop { name: "T1" } }
//     parts { id: 8  lane { lanes_next: [4] } }
//   }
constexpr char kExpectedBytes[] =
    "\x0a\x02" "A1"                    // 1: name "A1"
    "\x12\x08"                         // 2: parts, 8 bytes
      "\x08\x07"                       //   1: id 7
      "\x1a\x04"                       //   3: stop, 4 bytes
        "\x0a\x02" "T1"                //     1: name "T1"
    "\x12\x07"                         // 2: parts, 7 bytes
      "\x08\x08"                       //   1: id 8
      "\x12\x03"                       //   2: lane, 3 bytes
        "\x0a\x01\x04";                //     1: lanes_next packed [4]

const std::string_view kExpected(kExpectedBytes, sizeof(kExpectedBytes) - 1);

std::string Hex(std::string_view s) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (unsigned char c : s) {
    out += digits[c >> 4];
    out += digits[c & 0xf];
  }
  return out;
}

// The first `size` bytes of `buffer`, which is where wolaz::encode() writes.
template <class Buffer>
std::string_view View(const Buffer& buffer, const std::size_t size) {
  return std::string_view(buffer.data(), size);
}

void CheckBytes(std::string_view got, std::string_view expected) {
  if (got != expected) {
    std::fprintf(stderr, "  expected %s\n  got      %s\n",
                 Hex(expected).c_str(), Hex(got).c_str());
  }
  CHECK(got == expected);
}

// Encodes the example message.
void EncodeExample(encode::RoadSection& section) {
  section.name("A1");
  section.parts_add([](encode::RoadPart& part) {
    part.id(7);
    part.stop([](encode::RoadStop& stop) { stop.name("T1"); });
  });
  section.parts_add([](encode::RoadPart& part) {
    part.id(8);
    part.lane([](encode::RoadLane& lane) { lane.lanes_next({4}); });
  });
}

// 1. wolaz encode -----------------------------------------------------------

void test_wolaz_encode() {
  std::array<char, 64> buffer{};
  const wolaz::expected<std::size_t> size =
      wolaz::encode<encode::RoadSection>(buffer, &EncodeExample);
  CHECK(size.has_value());
  if (!size) return;
  CheckBytes(View(buffer, *size), kExpected);
}

// 2. stock protobuf decode, from the wolaz encode output --------------------

void test_protobuf_decode() {
  std::array<char, 64> buffer{};
  const auto size = wolaz::encode<encode::RoadSection>(buffer, &EncodeExample);
  CHECK(size.has_value());
  if (!size) return;

  RoadSection section;
  CHECK(section.ParseFromArray(buffer.data(), static_cast<int>(*size)));
  CHECK(section.name() == "A1");
  CHECK(section.parts_size() == 2);
  if (section.parts_size() != 2) return;
  CHECK(section.parts(0).id() == 7U);
  CHECK(section.parts(0).part_case() == RoadPart::kStop);
  CHECK(section.parts(0).stop().name() == "T1");
  CHECK(section.parts(1).id() == 8U);
  CHECK(section.parts(1).part_case() == RoadPart::kLane);
  CHECK(section.parts(1).lane().lanes_next_size() == 1);
  CHECK(section.parts(1).lane().lanes_next(0) == 4U);
}

// 3. building a message from the caller's own data --------------------------

struct MyLane {
  std::uint64_t id;
  std::vector<std::uint64_t> lanes_next;
};

struct MyStop {
  std::uint64_t id;
  std::string name;
};

void test_encode_from_data() {
  const std::vector<MyLane> my_lanes{{1, {10, 20, 30}}, {2, {}}, {3, {300}}};

  const std::vector<MyStop> my_stops{{1, "T1"}, {2, "T2"}};

  std::array<char, 128> buffer{};
  const auto size = wolaz::encode<encode::RoadSection>(
      buffer,
      [&](encode::RoadSection& section) {
        section.name("A1");
        for (const MyStop& my_stop : my_stops) {
          section.parts_add([&my_stop](encode::RoadPart& part) {
            part.id(my_stop.id);
            part.stop([&my_stop](encode::RoadStop& stop) {
              stop.name(my_stop.name);
            });
          });
        }
        for (const MyLane& my_lane : my_lanes) {
          section.parts_add([&my_lane](encode::RoadPart& part) {
            part.id(my_lane.id);
            part.lane([&my_lane](encode::RoadLane& lane) {
              // lane.lanes_next(my_lane.lanes_next);
              lane.lanes_next(wolaz::filter_transform(
                my_lane.lanes_next, 
                [](std::uint64_t a) { return wolaz::optional<uint64_t>{a}; }
              ));
            });
          });
        }
      });
  CHECK(size.has_value());
  if (!size) return;

  // Stock protobuf encodes the same message to the same bytes.
  RoadSection section;
  section.set_name("A1");
  for (MyStop const& my_stop : my_stops) {
    RoadPart* part = section.add_parts();
    part->set_id(my_stop.id);
    part->mutable_stop()->set_name(my_stop.name);
  }
  for (MyLane const& my_lane : my_lanes) {
    RoadPart* part = section.add_parts();
    part->set_id(my_lane.id);
    part->mutable_lane();
    for (std::uint64_t const a : my_lane.lanes_next) {
      part->mutable_lane()->add_lanes_next(a);
    }
  }
  // section.SerializeToArray(buffer.data(), static_cast<int>(section.ByteSizeLong()));
  CheckBytes(View(buffer, *size), section.SerializeAsString());
}

// 4. LEN prefixes wider than the guess --------------------------------------
//
// The first encode guesses a one-byte prefix for every LEN record, so a
// record of 128 bytes or more has to be moved once its length is known. The
// context then remembers the width, and the second encode, with the same
// context through internal_encode(), guesses right.

void EncodeLong(encode::RoadSection& section) {
  const std::string long_name(300, 'x');
  section.parts_add([&long_name](encode::RoadPart& part) {
    part.id(1);
    part.stop([&long_name](encode::RoadStop& stop) {
      stop.name(long_name);
    });
  });
}

void test_wide_prefix() {
  RoadSection expected;
  RoadPart* part = expected.add_parts();
  part->set_id(1);
  part->mutable_stop()->set_name(std::string(300, 'x'));
  const std::string expected_bytes = expected.SerializeAsString();

  std::array<char, 512> buffer{};
  encode::RoadSection::encoder_context context;
  for (int pass = 0; pass < 2; ++pass) {
    const auto size =
        wolaz::internal_encode<encode::RoadSection>(buffer, context, &EncodeLong);
    CHECK(size.has_value());
    if (size) CheckBytes(View(buffer, *size), expected_bytes);
  }
}

// 5. a buffer too small -----------------------------------------------------

void test_buffer_full() {
  // Every size short of the full message fails cleanly.
  for (std::size_t capacity = 0; capacity < kExpected.size(); ++capacity) {
    std::array<char, 64> buffer{};
    const auto size = wolaz::encode<encode::RoadSection>(
        wolaz::span<char>(buffer.data(), capacity), &EncodeExample);
    CHECK(!size.has_value());
    if (!size) CHECK(size.error() == wolaz::err::buffer_full);
  }
}

// 6. defaults ---------------------------------------------------------------

void test_defaults_not_written() {
  // proto3 fields without presence: a default value writes nothing.
  std::array<char, 16> buffer{};
  const auto size = wolaz::encode<encode::RoadPart>(
      buffer, [](encode::RoadPart& part) { part.id(0); });
  CHECK(size.has_value() && *size == 0U);

  // A oneof member has presence, so an empty one is still written.
  const auto with_stop = wolaz::encode<encode::RoadPart>(
      buffer, [](encode::RoadPart& part) {
        part.stop([](encode::RoadStop&) {});
      });
  CHECK(with_stop.has_value());
  if (with_stop) {
    CheckBytes(View(buffer, *with_stop), std::string_view("\x1a\x00", 2));
  }
}

}  // namespace

int main() {
  test_wolaz_encode();
  test_protobuf_decode();
  test_encode_from_data();
  test_wide_prefix();
  test_buffer_full();
  test_defaults_not_written();

  if (failures != 0) {
    std::fprintf(stderr, "\n%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all road_testwork encode tests passed\n");
  return 0;
}
