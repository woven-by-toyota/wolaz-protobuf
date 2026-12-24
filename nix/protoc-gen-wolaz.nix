# protoc-gen-wolaz, the protoc plugin, built against the package set's
# protobuf. It runs on the build machine: in a derivation, put it in
# nativeBuildInputs.
#
# warningsAsErrors builds with -Werror. It is off by default, so that a newer
# compiler's or protobuf's new warnings do not break the package for everyone
# using the overlay; the flake's own checks turn it on.
{ lib, stdenv, cmake, ninja, protobuf, src, version, warningsAsErrors ? false }:

stdenv.mkDerivation {
  pname = "protoc-gen-wolaz";
  inherit version src;

  nativeBuildInputs = [ cmake ninja ];
  buildInputs = [ protobuf ];

  cmakeFlags = [
    "-DWOLAZ_BUILD_PLUGIN=ON"
    "-DWOLAZ_BUILD_TESTS=ON"
    (lib.cmakeBool "WOLAZ_WARNINGS_AS_ERRORS" warningsAsErrors)
    # Use the package set's protobuf; never download one.
    "-DWOLAZ_LOCAL_DEPENDENCIES_ONLY=ON"
  ];

  # ctest: wolaz_roundtrip_test, which generates code with the plugin and
  # runs it. (wolaz_install_test does not apply: Nix gives absolute install
  # directories.)
  doCheck = true;

  # Only the plugin. The runtime, which the same CMake build installs, is
  # the `wolaz` package.
  postInstall = ''
    find "$out" -mindepth 1 -maxdepth 1 ! -name bin -exec rm -rf {} +
  '';

  meta = {
    description = "protoc plugin that generates Wolaz C++ encoders and decoders";
    license = lib.licenses.bsd3;
    mainProgram = "protoc-gen-wolaz";
    platforms = lib.platforms.unix;
  };
}
