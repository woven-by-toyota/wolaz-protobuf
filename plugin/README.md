# Wolaz protoc plugin

The `protoc` [plugin](https://protobuf.dev/reference/other/#plugins)
`protoc-gen-wolaz` for generating C++.

## Generating code

For each `foo.proto`, the plugin writes `foo.wolaz.hpp`. `protoc` only generates the
files named on the command line, so every transitive import has to be listed
too.

### In a Bazel build

```python
load("@com_google_protobuf//bazel:proto_library.bzl", "proto_library")
load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("//bazel:wolaz_proto_library.bzl", "wolaz_proto_library")

proto_library(
    name = "msample_proto",
    srcs = ["msample.proto"],
)

wolaz_proto_library(
    name = "msample_wolaz_proto",
    deps = [":msample_proto"],
)

cc_binary(
    name = "app",
    srcs = ["app.cc"],
    deps = [":msample_wolaz_proto"],  # generated headers and the runtime
)
```

`wolaz_proto_library` provides a `CcInfo`, so a `cc_library` or `cc_binary`
can depend on it directly and gets both the generated headers and
`//runtime:wolaz`. Headers are generated for every proto in the transitive
closure of `deps`, because each generated header includes the generated headers
of its imports.

The rule wraps an aspect, the same structure protobuf uses for
`upb_proto_library`; see `bazel/private/wolaz_proto_library_internal.bzl`.

To see the headers generated for a target:

```sh
bazel build //test:example_wolaz_proto
```

```sh
cat bazel-bin/test/example.wolaz.hpp
```

### In a CMake build

See [cmake/README.md](../cmake/README.md): build the plugin with
`-DWOLAZ_BUILD_PLUGIN=ON`, and generate code with `wolaz_generate()`.

### With protoc by hand

Build `protoc` and the plugin `protoc-gen-wolaz`.

```sh
bazel build @com_google_protobuf//:protoc //plugin:protoc-gen-wolaz
```

From the
[Well-Known Type](https://protobuf.dev/reference/protobuf/google.protobuf/)
`timestamp.proto`, generate code for `google/protobuf/timestamp.wolaz.hpp`.

```sh
bazel-bin/external/protobuf+/protoc \
    --plugin=protoc-gen-wolaz=bazel-bin/plugin/protoc-gen-wolaz \
    -I"$(bazel info output_base)/external/protobuf+/src" \
    --wolaz_out=. \
    google/protobuf/timestamp.proto
```

The `-I` path is where Bazel keeps protobuf's sources, including the
well-known types. `protoc` only generates code for the files named on the
command line, so list every transitive import as well. The Bazel rule handles
this for you.
