// A library's public header that includes a header wolaz_generate()
// generated, so the library installs that header too.

#ifndef ROAD_HPP
#define ROAD_HPP

#include <cstddef>

#include "test/road_testwork.wolaz.hpp"

namespace road {

// Encodes a road_testwork.RoadSection named `name` into `buffer`.
wolaz::expected<std::size_t> encode_section(wolaz::span<char> buffer,
                                            wolaz::string_view name);

}  // namespace road

#endif  // ROAD_HPP
