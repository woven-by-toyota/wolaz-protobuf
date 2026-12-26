// Encodes with the installed library, and decodes with the generated header
// it installed, through the include path its exported target gives.

#include <array>
#include <cstdio>

#include "road.hpp"

int main() {
  std::array<char, 64> buffer{};
  const auto size = road::encode_section(buffer, "main street");
  if (!size.has_value()) {
    std::fprintf(stderr, "encode failed\n");
    return 1;
  }
  const auto section = wolaz::decode<road_testwork::decode::RoadSection>(
      wolaz::span<const char>{buffer.data(), *size});
  if (!section.has_value() || section->name.value_or("") != "main street") {
    std::fprintf(stderr, "decode failed\n");
    return 1;
  }
  std::printf("all checks passed\n");
  return 0;
}
