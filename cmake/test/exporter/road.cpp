#include "road.hpp"

namespace road {

wolaz::expected<std::size_t> encode_section(const wolaz::span<char> buffer,
                                            const wolaz::string_view name) {
  return wolaz::encode<road_testwork::encode::RoadSection>(
      buffer, [name](road_testwork::encode::RoadSection& section) {
        section.name(name);
      });
}

}  // namespace road
