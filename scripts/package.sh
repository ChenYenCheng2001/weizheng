#!/usr/bin/env bash
# Package an installed build: dist/weizheng-<version>-<target>.tar.gz with bin/wz and lib/wz/*.so
# Usage: scripts/package.sh <build-dir> <version> <target> [out-dir]
set -euo pipefail

[[ $# -ge 3 ]] || { echo "usage: $0 <build-dir> <version> <target> [out-dir]" >&2; exit 2; }
build_dir=$1 version=$2 target=$3 out_dir=${4:-dist}

root="$(cd "$(dirname "$0")/.." && pwd)"
name="weizheng-${version}-${target}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cmake --install "$build_dir" --prefix "$work/$name" --strip >&2
cp "$root"/README*.md "$root"/{GUIDE.md,BENCHMARKS.md,LICENSE} "$work/$name/"
cp -r "$root/agent" "$work/$name/"

mkdir -p "$out_dir"
tar -C "$work" -czf "$out_dir/$name.tar.gz" "$name"
echo "$out_dir/$name.tar.gz"
