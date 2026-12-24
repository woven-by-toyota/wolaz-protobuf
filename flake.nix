{
  description = "Wolaz Protobuf: lazy view zero-allocation C++14 protoc plugin";

  # nixos-25.05 is the newest nixpkgs that supports Nix 2.15, which some
  # managed development environments still ship. Later nixpkgs need Nix 2.18.
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-25.05";

  outputs = { self, nixpkgs }:
    let
      inherit (nixpkgs) lib;

      # Keep in step with MODULE.bazel; //cmake:versions_test checks.
      version = "1.0.4";

      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forAllSystems = f: lib.genAttrs systems (system: f (pkgsFor system));
      pkgsFor = system: import nixpkgs {
        inherit system;
        overlays = [ self.overlays.default ];
      };

      # Only the files the CMake build uses, so that other changes, such as
      # to the Bazel build or the docs, do not rebuild the packages.
      src = lib.fileset.toSource {
        root = ./.;
        fileset = lib.fileset.unions [
          ./CMakeLists.txt
          ./cmake
          ./runtime/CMakeLists.txt
          ./runtime/include
          ./runtime/src
          ./plugin/CMakeLists.txt
          ./plugin/main.cpp
          ./test/road_testwork.proto
        ];
      };
    in
    {
      # Adds Wolaz to a package set, built with its own protobuf:
      #
      #   wolaz             the runtime library generated code uses
      #   protoc-gen-wolaz  the protoc plugin
      #   wolazGenerate     generates C++ from .proto files in a derivation
      #
      # In a derivation, put protobuf and protoc-gen-wolaz in
      # nativeBuildInputs and wolaz in buildInputs. That works unchanged in a
      # cross-compiling package set, such as pkgsCross.aarch64-multiplatform.
      overlays.default = final: prev: {
        wolaz = final.callPackage ./nix/wolaz.nix { inherit src version; };
        protoc-gen-wolaz = final.callPackage ./nix/protoc-gen-wolaz.nix { inherit src version; };
        wolazGenerate = final.callPackage ./nix/generate.nix { };
      };

      packages = forAllSystems (pkgs: {
        inherit (pkgs) wolaz protoc-gen-wolaz;
      });

      # Everything this repository's builds use: Bazel (through bazelisk,
      # which reads .bazelversion), Clang 18 as `clang` and Clang 20 as
      # `clang-20` for the Bazel configs, GCC, CMake and protobuf.
      devShells = forAllSystems (pkgs:
        let
          # Bazel compiles C++ with `clang`, not `clang++` (see .bazelrc).
          # nixpkgs' Clang adds the C++ standard library's include paths only
          # as `clang++`, so this runs `clang++` for C++ sources and `clang`
          # for everything else, C sources and links included.
          clangForBazel = name: clang: pkgs.writeShellScriptBin name ''
            for arg in "$@"; do
              case "$arg" in
                *.cc|*.cpp|*.cxx|*.C) exec ${clang}/bin/clang++ "$@" ;;
              esac
            done
            exec ${clang}/bin/clang "$@"
          '';
          # The Clangs the Bazel configs expect: Clang 18, the default, and
          # Clang 20 for --config=clang20. nixpkgs drops old LLVM versions,
          # so where one is gone this falls back to the package set's
          # default Clang, which is newer: the shell still evaluates, and
          # --config=clang20 only needs Clang 19 or later.
          # A removed package is usually an alias that throws, not a missing
          # attribute, so `or` alone would not catch it; tryEval does.
          orDefaultClang = name:
            let found = builtins.tryEval (pkgs.${name} or pkgs.clang);
            in if found.success then found.value else pkgs.clang;
          clangDefault = orDefaultClang "clang_18";
          clang20 = orDefaultClang "clang_20";
        in {
        default = pkgs.mkShell {
          packages = [
            pkgs.bazelisk
            (pkgs.writeShellScriptBin "bazel" ''exec ${pkgs.bazelisk}/bin/bazelisk "$@"'')
            (pkgs.lib.hiPrio (clangForBazel "clang" clangDefault))
            clangDefault
            (clangForBazel "clang-20" clang20)
            (pkgs.writeShellScriptBin "clang++-20" ''exec ${clang20}/bin/clang++ "$@"'')
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
            pkgs.protobuf
            pkgs.python3
          ];
        };
      });

      checks = forAllSystems (pkgs:
        let
          protos = lib.fileset.toSource {
            root = ./test;
            fileset = ./test/road_testwork.proto;
          };
          libcxxWolaz = pkgs.wolaz.override {
            stdenv = pkgs.llvmPackages.libcxxStdenv;
            warningsAsErrors = true;
          };

          generated = p: p.wolazGenerate {
            name = "road-testwork-wolaz";
            src = protos;
            protos = [ "road_testwork.proto" ];
          };

          # The round trip test, built without CMake from wolazGenerate's
          # headers and the runtime's pkg-config file.
          roundtrip = p: p.stdenv.mkDerivation {
            name = "wolaz-generate-roundtrip";
            src = ./cmake/test;
            nativeBuildInputs = [ p.buildPackages.pkg-config ];
            buildInputs = [ p.wolaz ];
            # The test checks its results itself; it is run where it can be.
            # roundtrip_test.cpp includes "test/road_testwork.wolaz.hpp".
            buildPhase = ''
              mkdir -p include/test
              cp ${generated p}/road_testwork.wolaz.hpp include/test/
              # In a cross build, pkg-config is $PKG_CONFIG, a prefixed name.
              pc=''${PKG_CONFIG:-pkg-config}
              $CXX -std=c++14 -Wall -Wextra -Werror -Iinclude \
                $($pc --cflags wolaz) roundtrip_test.cpp \
                $($pc --libs wolaz) -o roundtrip_test
            '';
            doCheck = true;
            checkPhase = "./roundtrip_test";
            installPhase = "install -D roundtrip_test $out/bin/roundtrip_test";
          };
        in
        {
          # With -Werror here, unlike the packages, so that new warnings show
          # up in the checks rather than in other people's builds.
          wolaz = pkgs.wolaz.override { warningsAsErrors = true; };
          protoc-gen-wolaz = pkgs.protoc-gen-wolaz.override { warningsAsErrors = true; };

          generated = generated pkgs;

          generate-roundtrip = roundtrip pkgs;

          # A CMake project using the installed packages: find_package(wolaz)
          # and wolaz_generate(), with protoc and the plugin from
          # nativeBuildInputs.
          # The runtime, and code generated by the plugin, compiled with
          # Clang and libc++ instead of libstdc++. libc++'s headers declare
          # less than libstdc++'s do, so a missing #include shows up here
          # first (as std::streamsize once did, without <ios>).
          libcxx-wolaz = libcxxWolaz;
          libcxx-generate-roundtrip = roundtrip (pkgs // {
            stdenv = pkgs.llvmPackages.libcxxStdenv;
            wolaz = libcxxWolaz;
          });

          cmake-consumer = pkgs.stdenv.mkDerivation {
            name = "wolaz-cmake-consumer";
            inherit src;
            cmakeDir = "../cmake/test/consumer";
            nativeBuildInputs = [ pkgs.cmake pkgs.ninja pkgs.protobuf pkgs.protoc-gen-wolaz ];
            buildInputs = [ pkgs.wolaz pkgs.protobuf ];
            doCheck = true;
            installPhase = "touch $out";
          };
        }
        // lib.optionalAttrs (pkgs.stdenv.hostPlatform.system == "x86_64-linux") {
          # The runtime and generated code cross-compiled for 64-bit ARM
          # Linux, with protoc and the plugin running on the build machine.
          # Built, not run.
          cross-aarch64-wolaz = pkgs.pkgsCross.aarch64-multiplatform.wolaz;
          cross-aarch64-generate-roundtrip =
            roundtrip pkgs.pkgsCross.aarch64-multiplatform;
        });
    };
}
