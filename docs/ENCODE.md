# Wolaz Encoder Generated Code Usage

See [plugin/README.md](../plugin/README.md) for instructions on how to generate code.

Each message become a generated C++ message class in the `package_name::encode` namespace,
with each field represented by lazy set-methods.

The function `wolaz::encode<M>(buffer, const function_ref<void(M&)>)` encodes a message `M`.
It takes a user-function
for filling in a message `M`. It creates an `M`, then calls the user-function to fill in
the fields of `M`, then encodes `M` to the buffer and returns the encoded message size.

Each set-method of the message class writes one field. You call them yourself, so the encoder never
holds a copy of your data:

| Field | Encoder set-method |
|---|---|
| singular scalar, string or bytes | `f(value)` |
| singular message | `f(fill)`, where `fill` is called with the submessage's encoder |
| repeated scalar | `f(range)` writes every element of any range with `begin()` and `end()`; `f_add(value)` writes one |
| repeated message | `f_add(fill)`, once per element |
| `map<K, V>` | `f_put(key, value)`, or `f_put(key, fill)` for a message `V`; `f_add(fill)` takes the entry's encoder |
| oneof | the member's method; call only one |

## Encoding Example

### road_testwork.proto file

[test/road_testwork.proto](../test/road_testwork.proto)

```proto
syntax = "proto3";

package road_testwork;

message RoadLane {
    repeated uint64 lanes_next = 1;
}

message RoadStop {
    string name = 1;
}

message RoadPart {
    uint64 id = 1;

    oneof part {
        RoadLane lane = 2;
        RoadStop stop = 3;
    }
}

message RoadSection {
    string name = 1;

    repeated RoadPart parts = 2;
}
```

### Generated encoders

For each message, the plugin generates an encoder class in a nested `encode`
namespace.

```c++
namespace road_testwork {
namespace encode {

class RoadSection final {
 public:
  // string name = 1;
  void name(const wolaz::string_view value) noexcept;

  // repeated RoadPart parts = 2;
  void parts_add(const wolaz::function_ref<void(RoadPart&)> fill);
};

class RoadPart final {
 public:
  // uint64 id = 1;
  void id(const std::uint64_t value) noexcept;

  // RoadLane lane = 2;
  void lane(const wolaz::function_ref<void(RoadLane&)> fill);

  // RoadStop stop = 3;
  void stop(const wolaz::function_ref<void(RoadStop&)> fill);
};

class RoadLane final {
 public:
  // repeated uint64 lanes_next = 1;
  template <class Range> void lanes_next(const Range& values);
  void lanes_next(const std::initializer_list<std::uint64_t> values);
  void lanes_next_add(const std::uint64_t value) noexcept;
};

}  // namespace encode
}  // namespace road_testwork
```

### Encoding API

Each message field setter takes an argument of type `function_ref<void(Message&)>` which
is a user message-filling function. Wolaz calls the user message-filling function
during encoding.

This design constrains the scope of the `Message` encoder instances.
This allows us to have a type-safe API which turns any programming mistakes into
compile-time errors, while not using any dynamic memory.
Do not try to extend the lifetime of the `Message` encoder outside of the message-filling function.

Write inline lambdas for the message-filling functions.
If your message-filling function needs other data then add that data to the lambda capture.

To encode a message to a buffer, call the `encode` function and pass it a buffer and a message-filling function.

```c++
#include <wolaz.hpp>
#include "road_testwork.wolaz.hpp"

char buffer[64];

wolaz::expected<std::size_t> const size = wolaz::encode<encode::RoadSection>(
    buffer,
    [](encode::RoadSection& section) {
      section.name("A1");
      section.parts_add([](encode::RoadPart& part) {
        part.id(7);
        part.stop([](encode::RoadStop& stop) {
          stop.name("T1");
        });
      });
      section.parts_add([](encode::RoadPart& part) {
        part.id(8);
        part.lane([](encode::RoadLane& lane) {
          lane.lanes_next({4});
        });
      });
    });
if (!size) return size.error();
```

### Encoding from our own data structures

Here are some example data structures made from
[**arene::base::inline_vector**](https://woven-by-toyota.github.io/arene-base/classarene_1_1base_1_1inline__vector.html)
and
[**arene::base::inline_string**](https://woven-by-toyota.github.io/arene-base/classarene_1_1base_1_1inline__string.html).


```c++
struct MyLane {
  uint64_t id;
  inline_vector<uint64_t, kMaxLanes> lanes_next;
};

struct MyStop {
  uint64_t id;
  inline_string<kMaxStopName> name;
};

inline_vector<MyLane, kMaxLanes> my_lanes;

inline_vector<MyStop, kMaxStops> my_stops;
```

Call the `encode` function, and give it a message-filling function that walks 
our data structures and fills out the message.

```c++
wolaz::expected<std::size_t> const size = wolaz::encode<encode::RoadSection>(
    buffer,
    [&](encode::RoadSection& section) {
      section.name("A1");
      for (MyStop const& my_stop : my_stops) {
        section.parts_add([&](encode::RoadPart& part) {
          part.id(my_stop.id);
          part.stop([&](encode::RoadStop& stop) {
            stop.name(wolaz::string_view(my_stop.name.data(), my_stop.name.size()));
          });
        });
      }
      for (MyLane const& my_lane : my_lanes) {
        section.parts_add([&](encode::RoadPart& part) {
          part.id(my_lane.id);
          part.lane([&](encode::RoadLane& lane) {
            lane.lanes_next(my_lane.lanes_next);  // any range of uint64_t
          });
        });
      }
    });
```

## Repeated fields

A repeated field has two kinds of method: `f(range)` writes every element of
a range in one call, and `f_add(...)` writes one element. Which to use
depends on the field:

| Field | Use | Why |
|---|---|---|
| packed scalar (the proto3 default, e.g. `lanes_next`) | `f(range)` | A packed field is one record holding every element, so the encoder needs them all in one call. `f_add(value)` writes a record per element: still valid, but larger, and not the bytes stock protobuf writes. |
| expanded scalar, `string`, `bytes` | `f(range)` or `f_add(value)` | Each element is a record of its own either way, so both write the same bytes. |
| message, map | a loop of `f_add(fill)` (or `f_put` for a map) | Each element is written by a callback; the loop can choose, say, a different oneof member per element. |

For a repeated message field, write a loop with `f_add`:

```c++
for (MyLane const& my_lane : my_lanes) {
  if (!my_lane.closed) {
    section.parts_add([&](encode::RoadPart& part) {
      part.id(my_lane.id);
      part.lane([&](encode::RoadLane& lane) {
        lane.lanes_next(my_lane.lanes_next);
      });
    });
  }
}

```

Use `f(range)` for **packed repeated scalar fields.**
`f(range)` writes a packed field as one packed record,
and an expanded field as one record per element. `f_add(value)` always
writes a record of its own.

`f(range)` takes any range with `begin()` and `end()` whose elements convert
to the field's type: a container, a `{...}` list, or a view. When the values
need filtering or converting first, pass a `wolaz::filter_transform(range, f)`
view rather than building a temporary container. `f` takes a const reference
to an input element and returns a `wolaz::optional` of the field's type; an
empty result skips the element:

```c++
// Only the lanes that are open.
lane.lanes_next(wolaz::filter_transform(my_lanes_next,
    [](MyLaneNext const& lane_next) {
      return lane_next.open
        ? wolaz::optional<std::uint64_t>{lane_next.id}
        : wolaz::nullopt;
    }));
```

## What to know

- **Field order.** Fields are written in the order you call the methods.
  Any order is valid protobuf. To get the same bytes as stock protobuf, call
  them in field-number order.
- **Defaults.** A field without presence, such as a plain proto3 scalar, is
  not written when it has its default value, as stock protobuf does not
  write it. `part.id(0)` writes nothing. A field with presence (proto2,
  `optional`, a oneof member, a message) is always written.
- **Buffer size.** If the buffer is too small, `wolaz::encode()` returns
  `wolaz::err::buffer_full`, and the buffer's contents are unspecified.
- **Lifetimes.** An encoder class is valid only inside the callback it is passed
  to. Do not keep it, or a reference to it, after the callback returns.
- **No validation.** `string` fields are not checked for valid UTF-8, and
  `required` fields are not checked for being set, as stock protobuf's
  encoder does not check either.
