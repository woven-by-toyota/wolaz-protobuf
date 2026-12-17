// Protobuf encode and decode benchmarks: stock Google protobuf and wolaz, on
// the messages and data of fleetbench's protobuf workload.
//
//   bazel run -c opt //benchmark:proto_benchmark
//
// For each fleetbench message type MessageN, the corpus is one stock message
// per fleetbench data shape for it (MessageN_Set_1, _Set_2, ...), and its
// stock encoding. Each benchmark iteration encodes or decodes the whole
// corpus.
//
//   BM_Encode/MessageN/Stock         SerializeToArray() into a buffer
//   BM_Encode/MessageN/Wolaz         wolaz::encode() into a buffer, reading
//                                    the same stock message
//   BM_Encode/MessageN/WolazContext  the same, keeping each message's
//                                    encoder_context between iterations
//   BM_Decode/MessageN/StockArena    ParseFromArray() into a new message on a
//                                    new arena, then matching Fleetbench getter
//   BM_Decode/MessageN/StockHeap     ParseFromArray() into a new message, then
//                                    matching Fleetbench getter
//   BM_Decode/MessageN/StockReused   ParseFromArray() into the same message,
//                                    then matching Fleetbench getter
//   BM_Decode/MessageN/Wolaz         wolaz::decode(), then every submessage
//                                    decoded and every field read
//
// wolaz decodes lazily, so a wolaz::decode() alone would skip most of the
// work. Reading every field and decoding every submessage makes it do at
// least what stock protobuf's eager parser does.
//
// BM_PROTO_Arena and BM_PROTO_NoArena are fleetbench's own protobuf
// workload, a sequence of stock message operations (creating, copying,
// merging, reflection and more, as well as encoding and decoding). wolaz has
// no equivalent of most of those operations, so these run with stock
// protobuf only, for reference.
//
// Before benchmarking, every corpus message is encoded by wolaz and checked
// to be byte-for-byte the stock encoding, and decoded by wolaz. With
// --check_only, the checks are all that runs.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "benchmark/benchmark.h"
#include "fleetbench/proto/lifecycle.h"
#include "google/protobuf/arena.h"
#include "wolaz.hpp"

#include "fleetbench/proto/Message0.bench.hpp"
#include "fleetbench/proto/Message1.bench.hpp"
#include "fleetbench/proto/Message2.bench.hpp"
#include "fleetbench/proto/Message3.bench.hpp"
#include "fleetbench/proto/Message4.bench.hpp"
#include "fleetbench/proto/Message5.bench.hpp"
#include "fleetbench/proto/Message6.bench.hpp"
#include "fleetbench/proto/Message7.bench.hpp"
#include "fleetbench/proto/Message8.bench.hpp"
#include "fleetbench/proto/Message9.bench.hpp"
#include "fleetbench/proto/access_message0.h"
#include "fleetbench/proto/access_message1.h"
#include "fleetbench/proto/access_message2.h"
#include "fleetbench/proto/access_message3.h"
#include "fleetbench/proto/access_message4.h"
#include "fleetbench/proto/access_message5.h"
#include "fleetbench/proto/access_message6.h"
#include "fleetbench/proto/access_message7.h"
#include "fleetbench/proto/access_message8.h"
#include "fleetbench/proto/access_message9.h"

namespace wolaz_bench {
namespace {

// The string fleetbench's setters take their string values from.
std::string& Source() {
  static std::string* s =
      new std::string(fleetbench::proto::kMaxValueStringSize, 'a');
  return *s;
}

template <class Stock, class Encoder, class Decoded>
class Corpus {
 public:
  using SetFunction = void (*)(int, Stock*, std::string*);
  using GetFunction = void (*)(int, Stock*);

  Corpus(const char* name, const int setters, const SetFunction set)
      : name_{name} {
    for (int i = 0; i < setters; ++i) {
      messages_.push_back(std::make_unique<Stock>());
      set(i, messages_.back().get(), &Source());
      encoded_.push_back(messages_.back()->SerializeAsString());
      total_bytes_ += encoded_.back().size();
      buffer_size_ = std::max(buffer_size_, encoded_.back().size());
    }
    contexts_.resize(messages_.size());
    reused_.resize(messages_.size());
    buffer_.resize(buffer_size_);
  }

  // Encodes and decodes every message with wolaz, and compares the encoding
  // with stock protobuf's.
  bool Check() {
    std::printf("%s: %zu messages, %zu bytes\n", name_, messages_.size(),
                total_bytes_);
    bool ok = true;
    for (std::size_t i = 0; i < messages_.size(); ++i) {
      const auto size = EncodeWolaz(i, nullptr);
      if (!size.has_value()) {
        std::fprintf(stderr, "%s #%zu: wolaz encode failed: %s\n", name_, i,
                     std::string(size.error().data(), size.error().size()).c_str());
        ok = false;
      } else if (*size != encoded_[i].size() ||
                 std::memcmp(buffer_.data(), encoded_[i].data(), *size) != 0) {
        std::fprintf(stderr,
                     "%s #%zu: wolaz encoding (%zu bytes) differs from "
                     "stock (%zu bytes)\n",
                     name_, i, *size, encoded_[i].size());
        ok = false;
      }
      if (!DecodeWolaz(i)) {
        std::fprintf(stderr, "%s #%zu: wolaz decode failed\n", name_, i);
        ok = false;
      }
    }
    return ok;
  }

  void Register(const GetFunction get) {
    Add("BM_Encode", "Stock", [this](std::size_t i) {
      return messages_[i]->SerializeToArray(buffer_.data(),
                                            static_cast<int>(buffer_.size()));
    });
    Add("BM_Encode", "Wolaz", [this](std::size_t i) {
      return EncodeWolaz(i, nullptr).has_value();
    });
    Add("BM_Encode", "WolazContext", [this](std::size_t i) {
      return EncodeWolaz(i, &contexts_[i]).has_value();
    });
    Add("BM_Decode", "StockArena", [this, get](std::size_t i) {
      google::protobuf::Arena arena;
      Stock* m = google::protobuf::Arena::Create<Stock>(&arena);
      if (!m->ParseFromArray(encoded_[i].data(),
                             static_cast<int>(encoded_[i].size()))) {
        return false;
      }
      get(static_cast<int>(i), m);
      return true;
    });
    Add("BM_Decode", "StockHeap", [this, get](std::size_t i) {
      Stock m;
      if (!m.ParseFromArray(encoded_[i].data(),
                            static_cast<int>(encoded_[i].size()))) {
        return false;
      }
      get(static_cast<int>(i), &m);
      return true;
    });
    Add("BM_Decode", "StockReused", [this, get](std::size_t i) {
      Stock& message = reused_[i];
      if (!message.ParseFromArray(encoded_[i].data(),
                                  static_cast<int>(encoded_[i].size()))) {
        return false;
      }
      get(static_cast<int>(i), &message);
      return true;
    });
    Add("BM_Decode", "Wolaz",
        [this](std::size_t i) { return DecodeWolaz(i); });
  }

 private:
  ::wolaz::expected<std::size_t> EncodeWolaz(
      const std::size_t i, typename Encoder::encoder_context* context) {
    const Stock& message = *messages_[i];
    const auto fill = [&message](Encoder& out) { Fill(out, message); };
    const ::wolaz::span<char> buffer{buffer_.data(), buffer_.size()};
    return context == nullptr
               ? ::wolaz::encode<Encoder>(buffer, fill)
               : ::wolaz::internal_encode<Encoder>(buffer, *context, fill);
  }

  bool DecodeWolaz(const std::size_t i) const {
    const auto decoded = ::wolaz::decode<Decoded>(
        ::wolaz::span<const char>{encoded_[i].data(), encoded_[i].size()});
    return decoded.has_value() && Walk(*decoded);
  }

  // Registers benchmark `group`/`name_`/`variant`, which runs `run` over the
  // whole corpus each iteration.
  template <class Run>
  void Add(const char* group, const char* variant, Run run) {
    const std::size_t count = messages_.size();
    const std::size_t bytes = total_bytes_;
    benchmark::RegisterBenchmark(
        std::string(group) + "/" + name_ + "/" + variant,
        [run, count, bytes](benchmark::State& state) {
          for (auto _ : state) {
            for (std::size_t i = 0; i < count; ++i) {
              bool ok = run(i);
              benchmark::DoNotOptimize(ok);
              if (!ok) {
                state.SkipWithError("failed");
                return;
              }
            }
            benchmark::ClobberMemory();
          }
          state.SetItemsProcessed(state.iterations() *
                                  static_cast<std::int64_t>(count));
          state.SetBytesProcessed(state.iterations() *
                                  static_cast<std::int64_t>(bytes));
        });
  }

  const char* name_;
  std::vector<std::unique_ptr<Stock>> messages_;
  std::vector<std::string> encoded_;
  std::vector<typename Encoder::encoder_context> contexts_;
  std::vector<Stock> reused_;
  std::vector<char> buffer_;
  std::size_t buffer_size_ = 0;
  std::size_t total_bytes_ = 0;
};

void BM_PROTO_Arena(benchmark::State& state) {
  fleetbench::proto::ProtoLifecycle lifecycle(10);
  for (auto _ : state) {
    google::protobuf::Arena arena;
    lifecycle.Init(&arena);
    lifecycle.Run();
  }
}

void BM_PROTO_NoArena(benchmark::State& state) {
  fleetbench::proto::ProtoLifecycle lifecycle(10);
  for (auto _ : state) {
    lifecycle.Init(nullptr);
    lifecycle.Run();
  }
}

}  // namespace
}  // namespace wolaz_bench

#define WOLAZ_BENCH_CORPUS(N)                                              \
  static wolaz_bench::Corpus<fleetbench::proto::Message##N,                \
                             fleetbench::proto::encode::Message##N,        \
                             fleetbench::proto::decode::Message##N>        \
      corpus##N{"Message" #N, fleetbench::proto::kMessage##N##MaxProtoSetters, \
                &fleetbench::proto::Message##N##_Set};                      \
  ok = corpus##N.Check() && ok;                                            \
  corpus##N.Register(&fleetbench::proto::Message##N##_Get);

int main(int argc, char** argv) {
  bool check_only = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--check_only") == 0) check_only = true;
  }

  bool ok = true;
  WOLAZ_BENCH_CORPUS(0)
  WOLAZ_BENCH_CORPUS(1)
  WOLAZ_BENCH_CORPUS(2)
  WOLAZ_BENCH_CORPUS(3)
  WOLAZ_BENCH_CORPUS(4)
  WOLAZ_BENCH_CORPUS(5)
  WOLAZ_BENCH_CORPUS(6)
  WOLAZ_BENCH_CORPUS(7)
  WOLAZ_BENCH_CORPUS(8)
  WOLAZ_BENCH_CORPUS(9)
  if (!ok) {
    std::fprintf(stderr, "wolaz disagrees with stock protobuf; not benchmarking\n");
    return 1;
  }
  if (check_only) {
    std::printf("wolaz encodes and decodes every corpus message like stock protobuf\n");
    return 0;
  }

  benchmark::RegisterBenchmark("BM_PROTO_Arena", wolaz_bench::BM_PROTO_Arena);
  benchmark::RegisterBenchmark("BM_PROTO_NoArena", wolaz_bench::BM_PROTO_NoArena);

  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
