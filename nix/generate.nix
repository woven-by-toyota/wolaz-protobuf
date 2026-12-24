# wolazGenerate: generates Wolaz C++ from .proto files, as a derivation whose
# output is the generated headers, for builds that do not use CMake. (A CMake
# build uses wolaz_generate() instead; see cmake/README.md.)
#
#   pkgs.wolazGenerate {
#     name = "road-protos";
#     src = ./proto;                  # the import directory
#     protos = [ "maps/road.proto" ];  # relative to src
#   }
#
# gives $out/maps/road.wolaz.hpp. Add $out to the include path, and link the
# `wolaz` runtime package. protoc and the plugin run on the build machine,
# so this works the same in a cross-compiling package set.
{ lib, stdenvNoCC, buildPackages }:

{ name, src, protos, importDirs ? [ "." ] }:

stdenvNoCC.mkDerivation {
  inherit name src;
  nativeBuildInputs = [ buildPackages.protobuf buildPackages.protoc-gen-wolaz ];
  dontConfigure = true;
  buildPhase = ''
    runHook preBuild
    mkdir -p "$out"
    protoc \
      ${lib.concatMapStringsSep " " (dir: "-I ${lib.escapeShellArg dir}") importDirs} \
      --wolaz_out="$out" \
      ${lib.escapeShellArgs protos}
    runHook postBuild
  '';
  dontInstall = true;
}
