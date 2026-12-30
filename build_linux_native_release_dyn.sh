#!/bin/sh

# This file builds a release distribution of C13, that dynamically links Qt and other system libraries.

# Such a build may be redistributable in a package or build script repository if all dependencies
# are correctly specified and installed on a target system.

set -eu

RUST_TARGET_PATH="$PWD/target/Linux-GCC-Native-Release-Dyn/target/release"

mkdir -p target

pushd rust
cargo build -p fe56_capi --release --target-dir ../target/Linux-GCC-Native-Release-Dyn/target
popd

pushd cpp/c13
cmake -S . -B ../../target/Linux-GCC-Native-Release-Dyn/build -DCMAKE_BUILD_TYPE=Release -DRUST_TARGET_PATH=$RUST_TARGET_PATH
popd

pushd target/Linux-GCC-Native-Release-Dyn/build
cmake --build . --parallel
cmake --install . --prefix ../install
popd
