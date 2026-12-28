#!/bin/sh

# This file builds a debug distribution of C13, that dynamically links Qt, and includes debug assertions.

# Currently it will generate a working executable using a local distribution of Qt installed on the system.

set -eu

RUST_TARGET_PATH="$PWD/target/Linux-GCC-Native-Debug-Dyn/target/debug"

mkdir -p target

# hack to enable clangd
mkdir -p target/Windows-MSVC-x64-Debug-MD
ln -sfn ../Linux-GCC-Native-Debug-Dyn/build target/Windows-MSVC-x64-Debug-MD/build

pushd rust
cargo build -p fe56_capi --target-dir ../target/Linux-GCC-Native-Debug-Dyn/target
popd

pushd cpp/c13
cmake -S . -B ../../target/Linux-GCC-Native-Debug-Dyn/build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DRUST_TARGET_PATH=$RUST_TARGET_PATH
popd

pushd target/Linux-GCC-Native-Debug-Dyn/build
cmake --build . --parallel
cmake --install . --prefix ../install
popd
