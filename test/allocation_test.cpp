// Checks that wolaz decodes and encodes without heap allocation.
//
// Replaces the global operator new and, where no sanitizer already does, the
// C allocation functions, with versions that count their calls. The input is
// encoded with stock protobuf first, which allocates. Then every field of it,
// to every depth, is decoded with wolaz and encoded again into a fixed
// buffer, and the count must not have changed.
//
// Clang's function effect analysis checks the same at compile time, for the
// functions marked WOLAZ_NONALLOCATING (bazel test --config=clang20). This
// test also covers what that analysis leaves out, the encoder's fill
// callbacks, and works with every compiler.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

#include <wolaz.hpp>

#include "test/example.pb.h"
#include "test/example.wolaz.hpp"
#include "test/road_testwork.pb.h"
#include "test/road_testwork.wolaz.hpp"

namespace {

std::atomic<long> allocations{0};

}  // namespace

// The C++ allocation functions. The others, such as the array and nothrow
// forms, call these.
//
// They allocate with malloc() and free with free(). Optimizing GCC inlines
// them into their callers and then warns, wrongly, that memory from operator
// new is passed to free(); with -Werror that fails the build.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void* operator new(std::size_t size) {
  ++allocations;
  if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
  throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t align) {
  ++allocations;
  const std::size_t a = static_cast<std::size_t>(align);
  if (void* p = std::aligned_alloc(a, ((size + a - 1) / a) * a)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
  std::free(p);
}

// The C allocation functions, on glibc, unless a sanitizer has replaced
// them already. operator new above calls these, so it is counted twice,
// which does not matter: only whether the count changes does.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || \
    __has_feature(memory_sanitizer)
#define WOLAZ_TEST_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define WOLAZ_TEST_SANITIZED 1
#endif

#if defined(__GLIBC__) && !defined(WOLAZ_TEST_SANITIZED)
extern "C" {
void* __libc_malloc(std::size_t) noexcept;
void* __libc_calloc(std::size_t, std::size_t) noexcept;
void* __libc_realloc(void*, std::size_t) noexcept;
void* __libc_memalign(std::size_t, std::size_t) noexcept;

void* malloc(std::size_t size) noexcept {
  ++allocations;
  return __libc_malloc(size);
}
void* calloc(std::size_t count, std::size_t size) noexcept {
  ++allocations;
  return __libc_calloc(count, size);
}
void* realloc(void* p, std::size_t size) noexcept {
  ++allocations;
  return __libc_realloc(p, size);
}
void* aligned_alloc(std::size_t align, std::size_t size) noexcept {
  ++allocations;
  return __libc_memalign(align, size);
}
}
#endif

namespace {

int failures = 0;

#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,       \
                   __LINE__, #cond);                                    \
      ++failures;                                                       \
    }                                                                   \
  } while (0)

// The number of allocations `f` makes.
template <class F>
long allocations_during(F&& f) {
  const long before = allocations.load();
  f();
  return allocations.load() - before;
}

namespace ex = wolaz::example;

// Reads every field of a decoded message, to every depth, and adds up
// something from each, so that nothing is optimized away.
std::int64_t walk(const ex::decode::Inner& m) {
  std::int64_t sum = m.value.value_or(0);
  for (const std::int32_t n : m.numbers) sum += n;
  return sum;
}

std::int64_t walk(const ex::decode::Coverage& m) {
  std::int64_t sum = m.explicit_zero.value_or(0) + m.implicit_zero.value_or(0);
  if (m.nested) sum += walk(*m.nested.get());
  for (const auto& inner : m.nested_list) sum += walk(*inner.get());
  sum += static_cast<std::int64_t>(m.colour.value_or(ex::decode::Colour{}));
  for (const ex::decode::Colour c : m.colours) sum += static_cast<std::int64_t>(c);
  sum += static_cast<std::int64_t>(m.raw.value_or("").size());
  for (const std::int64_t n : m.packed_longs) sum += n;
  for (const auto& entry : m.counts) {
    const auto e = entry.get();
    sum += static_cast<std::int64_t>(e->key.value_or("").size()) +
           e->value.value_or(0);
  }
  sum += m.choice_int.value_or(0) +
         static_cast<std::int64_t>(m.choice_string.value_or("").size());
  if (m.choice_message) sum += walk(*m.choice_message.get());
  if (m.self) sum += walk(*m.self.get());
  return sum;
}

std::int64_t walk(const road_testwork::decode::RoadSection& m) {
  std::int64_t sum = static_cast<std::int64_t>(m.name.value_or("").size());
  for (const auto& part_view : m.parts) {
    const auto part = part_view.get();
    sum += static_cast<std::int64_t>(part->id.value_or(0));
    if (part->lane) {
      // Held in a variable: a range-for over a member of get()'s temporary
      // result would outlive it.
      const auto lane = part->lane.get();
      for (const std::uint64_t next : lane->lanes_next) {
        sum += static_cast<std::int64_t>(next);
      }
    }
    if (part->stop) {
      sum += static_cast<std::int64_t>(part->stop.get()->name.value_or("").size());
    }
  }
  return sum;
}

ex::Coverage stock_coverage() {
  ex::Coverage m;
  m.set_explicit_zero(0);
  m.set_implicit_zero(7);
  m.mutable_nested()->set_value(1);
  m.mutable_nested()->add_numbers(2);
  for (int i = 0; i < 20; ++i) {
    ex::Inner* inner = m.add_nested_list();
    inner->set_value(i);
    for (int j = 0; j < i; ++j) inner->add_numbers(j * 1000);
  }
  m.set_colour(ex::COLOUR_GREEN);
  m.add_colours(ex::COLOUR_RED);
  m.add_colours(ex::COLOUR_GREEN);
  m.set_raw(std::string(300, 'r'));  // a LEN prefix of two bytes
  for (int i = 0; i < 100; ++i) m.add_packed_longs(-i * 123456789LL);
  (*m.mutable_counts())["one"] = 1;
  (*m.mutable_counts())["two"] = 2;
  m.mutable_choice_message()->set_value(3);
  // A recursive message, three deep.
  m.mutable_self()->set_implicit_zero(8);
  m.mutable_self()->mutable_self()->set_raw("deep");
  return m;
}

road_testwork::RoadSection stock_section() {
  road_testwork::RoadSection m;
  m.set_name("section");
  for (int i = 0; i < 10; ++i) {
    road_testwork::RoadPart* part = m.add_parts();
    part->set_id(static_cast<std::uint64_t>(i));
    if (i % 2 == 0) {
      for (int j = 0; j < i; ++j) {
        part->mutable_lane()->add_lanes_next(static_cast<std::uint64_t>(j));
      }
    } else {
      part->mutable_stop()->set_name("stop");
    }
  }
  return m;
}

void test_decode_does_not_allocate() {
  const std::string coverage = stock_coverage().SerializeAsString();
  const std::string section = stock_section().SerializeAsString();
  std::int64_t sum = 0;
  CHECK(allocations_during([&] {
          const auto c = wolaz::decode<ex::decode::Coverage>(coverage);
          if (c) sum += walk(*c);
          const auto s =
              wolaz::decode<road_testwork::decode::RoadSection>(section);
          if (s) sum += walk(*s);
        }) == 0);
  CHECK(sum != 0);

  // Malformed input fails without allocating too.
  const std::string bad = coverage.substr(0, coverage.size() / 2);
  CHECK(allocations_during([&] {
          const auto c = wolaz::decode<ex::decode::Coverage>(bad);
          if (c) sum += walk(*c);
        }) == 0);
}

void test_encode_does_not_allocate() {
  // The encoders' input. Built before counting starts.
  const std::vector<std::int64_t> longs{1, -2, 300000, -4000000000LL};
  const std::vector<ex::decode::Colour> colours{ex::decode::Colour::COLOUR_RED,
                                                ex::decode::Colour::COLOUR_GREEN};
  static char coverage_buffer[8192];
  static char section_buffer[1024];
  static char small_buffer[10];
  wolaz::expected<std::size_t> coverage_size{wolaz::err::buffer_full};
  wolaz::expected<std::size_t> section_size{wolaz::err::buffer_full};
  wolaz::expected<std::size_t> full_size{wolaz::err::buffer_full};
  ex::encode::Coverage::encoder_context context{};

  CHECK(allocations_during([&] {
          const auto fill = [&](ex::encode::Coverage& m) {
            m.explicit_zero(0);
            m.implicit_zero(7);
            m.nested([](ex::encode::Inner& inner) {
              inner.value(1);
              inner.numbers({2, 3, 4});
            });
            for (int i = 0; i < 20; ++i) {
              m.nested_list_add([i](ex::encode::Inner& inner) {
                inner.value(i);
                inner.numbers_add(i * 1000);
              });
            }
            m.colour(ex::decode::Colour::COLOUR_GREEN);
            m.colours(colours);
            m.raw(wolaz::string_view("raw bytes"));
            m.packed_longs(longs);
            m.counts_put("one", 1);
            m.counts_add([](ex::encode::Coverage_CountsEntry& e) {
              e.key("two");
              e.value(2);
            });
            m.choice_message([](ex::encode::Inner& inner) { inner.value(3); });
            m.self([](ex::encode::Coverage& self) {
              self.implicit_zero(8);
              self.self([](ex::encode::Coverage& deep) { deep.raw("deep"); });
            });
          };
          coverage_size =
              wolaz::encode<ex::encode::Coverage>(coverage_buffer, fill);
          // Again with a context kept from the first time.
          coverage_size = wolaz::internal_encode<ex::encode::Coverage>(
              coverage_buffer, context, fill);
          section_size = wolaz::encode<road_testwork::encode::RoadSection>(
              section_buffer, [](road_testwork::encode::RoadSection& m) {
                m.name("section");
                m.parts_add([](road_testwork::encode::RoadPart& part) {
                  part.id(1);
                  part.lane([](road_testwork::encode::RoadLane& lane) {
                    lane.lanes_next({1, 2, 3});
                  });
                });
              });
          // A buffer too small fails without allocating too.
          full_size = wolaz::encode<ex::encode::Coverage>(small_buffer, fill);
        }) == 0);
  CHECK(coverage_size.has_value());
  CHECK(section_size.has_value());
  CHECK(!full_size.has_value());

  // What was written is what was meant: stock protobuf reads it back.
  ex::Coverage coverage;
  CHECK(coverage.ParseFromArray(coverage_buffer,
                                static_cast<int>(*coverage_size)));
  CHECK(coverage.nested_list_size() == 20);
  CHECK(coverage.packed_longs_size() == 4);
  CHECK(coverage.counts().at("two") == 2);
  CHECK(coverage.self().self().raw() == "deep");
  road_testwork::RoadSection section;
  CHECK(section.ParseFromArray(section_buffer,
                               static_cast<int>(*section_size)));
  CHECK(section.parts(0).lane().lanes_next_size() == 3);
}

// The counter itself works. Since C++14 a compiler may remove an allocation
// whose result is never used ([expr.new], N3664), and std::allocator's
// too, so each result is stored through a volatile pointer, which the
// compiler must assume is read.
void test_counter_counts() {
  CHECK(allocations_during([] {
          int* volatile p = new int(1);
          delete p;
        }) > 0);
  CHECK(allocations_during([] {
          std::vector<int> v(1000);
          int* volatile p = v.data();
          static_cast<void>(p);
        }) > 0);
}

}  // namespace

int main() {
  test_counter_counts();
  test_decode_does_not_allocate();
  test_encode_does_not_allocate();
  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all checks passed\n");
  return 0;
}
