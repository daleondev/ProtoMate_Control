#!/usr/bin/env bash
# Build the optional standalone verifier with the project's pinned frontend ABI.
set -euo pipefail

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
cache="$project/build/clang-tidy-plugin"
pinned_source="$cache/source"
source_tree="$cache/reflection-source"
build_tree="$cache/reflection-tools"
patch_file="$project/scripts/clang-tidy/p2996-reflection.patch"
bash "$project/scripts/clang-tidy/build-style-check.sh"

exec 9>"$cache/reflection-build.lock"
flock 9
IFS= read -r revision <"$cache/build.stamp"
if [[ ! -e $source_tree/.git ]]; then
    git -C "$pinned_source" worktree add --no-checkout --detach "$source_tree" "$revision"
    git -C "$source_tree" sparse-checkout set --no-cone /cmake/ /llvm/ /clang/ /clang-tools-extra/ \
        '!/llvm/test/' '!/llvm/docs/' '!/llvm/examples/' '!/llvm/benchmarks/' \
        '!/clang/test/' '!/clang/docs/' '!/clang-tools-extra/test/' '!/clang-tools-extra/docs/'
    git -C "$source_tree" checkout --detach "$revision"
fi
if [[ $(git -C "$source_tree" rev-parse HEAD) != "$revision" ]]; then
    printf '%s\n' "The verifier worktree does not match the pinned compiler revision." >&2
    exit 1
fi
if git -C "$source_tree" apply --check "$patch_file" 2>/dev/null; then
    git -C "$source_tree" apply "$patch_file"
else
    git -C "$source_tree" apply --reverse --check "$patch_file"
fi

mkdir -p "$build_tree"
image=ghcr.io/daleondev/pneumo-devcontainer@sha256:1c10d580f47f4fa402da038896027629ded2d94de4ddd0f382f8a63830fae3e7
container=(docker run --rm --pull=never --network=none --read-only --cap-drop=ALL
    --security-opt=no-new-privileges --tmpfs /tmp --user "$(id -u):$(id -g)"
    --mount "type=bind,src=$project,dst=$project,readonly"
    --mount "type=bind,src=$build_tree,dst=$build_tree"
    --workdir "$project" "$image")
"${container[@]}" cmake -S "$source_tree/llvm" -B "$build_tree" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=/opt/clang-p2996/bin/clang \
    -DCMAKE_CXX_COMPILER=/opt/clang-p2996/bin/clang++ -DCMAKE_CXX_FLAGS=-stdlib=libstdc++ \
    '-DCMAKE_CXX_FLAGS_RELEASE=-O0 -g0 -DNDEBUG' '-DCMAKE_C_FLAGS_RELEASE=-O0 -g0 -DNDEBUG' \
    -DLLVM_USE_LINKER=/opt/clang-p2996/bin/ld.lld '-DLLVM_ENABLE_PROJECTS=clang;clang-tools-extra' \
    -DLLVM_TARGETS_TO_BUILD= -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-unknown-linux-gnu \
    -DLLVM_ENABLE_ASSERTIONS=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_ZLIB=OFF \
    -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
    -DLLVM_INCLUDE_DOCS=OFF -DCLANG_INCLUDE_TESTS=OFF -DCLANG_INCLUDE_DOCS=OFF \
    -DLLVM_EXPORT_SYMBOLS_FOR_PLUGINS=ON
"${container[@]}" cmake --build "$build_tree" --target clang-tidy --parallel "${PROTOMATE_STYLE_JOBS:-4}"
"${container[@]}" "$build_tree/bin/clang-tidy" --load="$cache/protomate-style.so" \
    '--checks=-*,bugprone-reserved-identifier,readability-identifier-naming' \
    "$project/scripts/clang-tidy/tests/reflection.cpp" -- -std=c++26 -freflection \
    -fparameter-reflection -fannotation-attributes -fexpansion-statements \
    --target=x86_64-unknown-linux-gnu -resource-dir=/opt/clang-p2996/lib/clang/21 -nostdinc++ \
    -isystem /opt/clang-p2996/include/x86_64-unknown-linux-gnu/c++/v1 \
    -isystem /opt/clang-p2996/include/c++/v1
printf 'Verifier executable: %s\n' "$build_tree/bin/clang-tidy"
