// Helpers for the generated benchmark glue, *.bench.hpp.

#ifndef WOLAZ_BENCHMARK_BENCH_SUPPORT_HPP
#define WOLAZ_BENCHMARK_BENCH_SUPPORT_HPP

#include <cstddef>
#include <string>

#include "absl/strings/cord.h"
#include "benchmark/benchmark.h"
#include "wolaz.hpp"

namespace wolaz_bench {

// A stock protobuf string or bytes field's value, as the wolaz encoder takes
// it. The view is valid until the next call.
inline ::wolaz::string_view View(const std::string& s) {
  return ::wolaz::string_view{s.data(), s.size()};
}
inline ::wolaz::string_view View(const absl::Cord& c) {
  // Small cords are flat. Copying the others is not free, but stock
  // protobuf's encoder walks the cord's chunks too.
  thread_local std::string flat;
  if (const auto view = c.TryFlat()) {
    return ::wolaz::string_view{view->data(), view->size()};
  }
  flat.clear();
  absl::CopyCordToString(c, &flat);
  return View(flat);
}

// Keeps the compiler from discarding a decoded value.
template <class T>
inline void Receive(T value) {
  benchmark::DoNotOptimize(value);
}
inline void Receive(const ::wolaz::string_view value) {
  const char* data = value.data();
  std::size_t size = value.size();
  benchmark::DoNotOptimize(data);
  benchmark::DoNotOptimize(size);
}

}  // namespace wolaz_bench

#endif  // WOLAZ_BENCHMARK_BENCH_SUPPORT_HPP
