#!/usr/bin/env bash
# Build the Wetrix product on this Linux host, without Docker.
#
# tools/linux-build/build_linux_runtime.sh runs each step in AquaAqua's Ubuntu 24.04 container (for the
# Steam Deck). Here the steps run directly, with the same environment the container sets: clang, lld,
# and PCSX2's dependencies built by tools/linux-build/build-deps.sh into /opt/rrv-deps. At low
# priority, 4 jobs.
#
#   wetrix-scripts/build_linux_native.sh COMMIT      -> local/app/<version>-linux/AquaAqua/bin/AquaAqua
#
# Needs: a committed tree (the build clones it), generated/rr5 (scripts/wetrix_generate.py) and
# build-deps/pcsx2-2.8.2 (scripts/prepare_dependencies.py --prepare).
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
(( $# == 1 )) || { echo "usage: $0 COMMIT" >&2; exit 2; }
full=$(git -C "$repo" rev-parse "$1")
commit=${full:0:7}
deps="${RRV_DEPS:-/opt/rrv-deps}"
work="${AQUA_BUILD_DIR:-$repo/build/aqua}"
mkdir -p "$work"
# One persistent checkout and build directory: each run checks out COMMIT there and ninja rebuilds
# only what changed (a fresh clone recompiles all ~19,000 generated files, about 40 minutes).
root="$work/linux-root"
# A new directory whenever the bridge patches change (the build is skipped while a manifest exists).
bridge="${WETRIX_BRIDGE_DIR:-$work/linux-bridge-hud24}"
build="$root/build-product-linux-x86_64"
jobs="${WETRIX_JOBS:-4}"

host() {  # the container's environment, on this host
    (cd "$1" && env PATH="/usr/bin:$PATH" PKG_CONFIG_PATH="$deps/lib/pkgconfig" CMAKE_PREFIX_PATH="$deps" \
        LD_LIBRARY_PATH="$deps/lib" CC=clang CXX=clang++ LDFLAGS=-fuse-ld=lld \
        CMAKE_BUILD_PARALLEL_LEVEL="$jobs" nice -n 19 taskset -c 0-3 bash -c "$2")
}

echo "== clone $root"
if [[ ! -d "$root" ]]; then
    git clone -q --no-local --no-checkout "$repo" "$root"
fi
# The links made below are not in .gitignore as links; keep the checkout clean for the bridge manifest.
printf '/build-deps\n/runtime-deps\n/generated\n/linux-bridge*\n' > "$root/.git/info/exclude"
git -C "$root" fetch -q "$repo" "+refs/heads/*:refs/remotes/origin/*"
git -C "$root" checkout -q --detach "$full"

# The bridge is PCSX2's GS and depends only on the pinned PCSX2 tree and tools/patches/pcsx2, not on
# game code, so one build serves every commit until those change.
echo "== bridge $bridge"
if [[ ! -f "$bridge/rrv-pcsx2-gs-bridge-manifest.json" ]]; then
    host "$root" "CMAKE_BUILD_TYPE=Release PCSX2_GS_BRIDGE_BUILD_DIR='$bridge' \
        PCSX2_SOURCE_DIR='$repo/build-deps/pcsx2-2.8.2' scripts/build_pcsx2_gs_bridge.sh"
fi

echo "== links"
for link in build-deps runtime-deps generated; do
    [[ -e "$root/$link" || -L "$root/$link" ]] || ln -s "$repo/$link" "$root/$link"
done
for src in "$bridge" "$bridge"-source-*; do
    [[ -e "$src" && ! -e "$root/$(basename "$src")" ]] && ln -s "$src" "$root/$(basename "$src")"
done

echo "== product $build"
host "$root" "python3 scripts/build_product_runtime.py \
    --build-root '$build' --cmake-source-root '$root' \
    --bridge-manifest '$bridge/rrv-pcsx2-gs-bridge-manifest.json' \
    --pcsx2-spu2-source '$repo/build-deps/pcsx2-2.8.2' --parallel $jobs --incremental"
name="wetrix-$commit"
echo "== package runtime/$name and local/app"
rm -rf "$repo/runtime/$name"
host "$repo" "python3 scripts/package_gate4_product.py --build '$build' --name '$name' && \
    python3 scripts/package_gate4_product.py --verify --name '$name' && \
    python3 scripts/package_aqua_linux.py --runtime '$name'"
echo "== done: game binary local/app/*-linux/AquaAqua/bin/AquaAqua (run it with wetrix-scripts/run_product.sh)"
