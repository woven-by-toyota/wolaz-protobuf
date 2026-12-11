"""bench_glue_library(): runs protoc-gen-wolaz-bench over a proto_library.

Like wolaz_proto_library(), the generation runs as an aspect on the
proto_library, so that the headers land beside the .proto under the bin
directory and its generated .pb.h and .wolaz.hpp, wherever the proto_library
lives. Unlike it, imports are not followed: the plugin rejects them.
"""

load("@com_google_protobuf//bazel/common:proto_common.bzl", "proto_common")
load("@com_google_protobuf//bazel/common:proto_info.bzl", "ProtoInfo")
load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")

_BenchGlueInfo = provider(
    doc = "The .bench.hpp files generated for one proto_library.",
    fields = {
        "hdrs": "(list[File]) generated headers",
        "include": "(str) the include path they are relative to",
    },
)

def _include_dir(ctx, proto_info):
    root = proto_info.proto_source_root
    if root == ".":
        return ctx.bin_dir.path
    if root.startswith(ctx.bin_dir.path):
        return root
    return ctx.bin_dir.path + "/" + root

def _aspect_impl(target, ctx):
    proto_info = target[ProtoInfo]
    hdrs = proto_common.declare_generated_files(
        actions = ctx.actions,
        proto_info = proto_info,
        extension = ".bench.hpp",
    )
    if hdrs:
        proto_common.compile(
            actions = ctx.actions,
            proto_info = proto_info,
            proto_lang_toolchain_info = ctx.attr._toolchain[proto_common.ProtoLangToolchainInfo],
            generated_files = hdrs,
        )
    return [_BenchGlueInfo(hdrs = hdrs, include = _include_dir(ctx, proto_info))]

_bench_glue_aspect = aspect(
    implementation = _aspect_impl,
    attrs = {
        "_toolchain": attr.label(default = Label("//benchmark:wolaz_bench_toolchain")),
    },
    required_providers = [ProtoInfo],
    provides = [_BenchGlueInfo],
)

def _impl(ctx):
    infos = [dep[_BenchGlueInfo] for dep in ctx.attr.deps]
    hdrs = [h for info in infos for h in info.hdrs]
    return [
        DefaultInfo(files = depset(hdrs)),
        CcInfo(compilation_context = cc_common.create_compilation_context(
            headers = depset(hdrs),
            includes = depset([info.include for info in infos]),
        )),
    ]

bench_glue_library = rule(
    implementation = _impl,
    doc = """Generates the benchmark's Fill() and Walk() for proto_libraries.

Returns the headers only: a cc_library that uses them also needs the stock
cc_proto_library, the wolaz_proto_library and //benchmark:bench_support.""",
    attrs = {
        "deps": attr.label_list(
            aspects = [_bench_glue_aspect],
            providers = [ProtoInfo],
        ),
    },
    provides = [CcInfo],
)
