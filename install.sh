#!/usr/bin/env bash
# Install wz (weizheng) for the current user and teach Claude Code to use it. (Windows: install.ps1)
#   curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
# Changes $PREFIX/bin/wz, $PREFIX/lib/wz, $PREFIX/share/weizheng and the file ~/.claude/rules/wz.md.
# Env: WZ_REPO (owner/name), WZ_VERSION (default: latest), WZ_PREFIX (default: ~/.local),
#   WZ_NO_AGENT=1 skips the last one, WZ_BASE_URL (download folder, for testing).
set -euo pipefail

REPO="${WZ_REPO:-ChenYenCheng2001/weizheng}"
VERSION="${WZ_VERSION:-latest}"
PREFIX="${WZ_PREFIX:-$HOME/.local}"

die() { echo "error: $*" >&2; exit 1; }
for c in curl tar uname install; do command -v "$c" >/dev/null || die "missing command: $c"; done

[[ "$(uname -s)" == Linux ]] || die "this installer is for Linux; Windows: install.ps1, macOS: build from source"
case "$(uname -m)" in
  x86_64 | amd64) target=linux-x86_64 ;;
  *) die "no Linux build for $(uname -m) yet; build from source: https://github.com/$REPO" ;;
esac

if [[ "$VERSION" == latest ]]; then
  url="$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/$REPO/releases/latest")"
  tag="${url##*/}"
  [[ "$tag" == v* ]] || die "no release found for $REPO"
else
  tag="v${VERSION#v}"
fi
version="${tag#v}"
asset="weizheng-$version-$target.tar.gz"
base="${WZ_BASE_URL:-https://github.com/$REPO/releases/download/$tag}"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

echo "downloading $asset ..."
curl -fsSL -o "$tmp/$asset" "$base/$asset"
curl -fsSL -o "$tmp/SHA256SUMS" "$base/SHA256SUMS"

expected="$(awk -v f="$asset" '$2 == f { print $1 }' "$tmp/SHA256SUMS")"
[[ -n "$expected" ]] || die "$asset not listed in SHA256SUMS"
actual="$(sha256sum "$tmp/$asset" | awk '{ print $1 }')"
[[ "$actual" == "$expected" ]] || die "checksum mismatch for $asset"

tar -xzf "$tmp/$asset" -C "$tmp"
src="$tmp/weizheng-$version-$target"
install -d "$PREFIX/bin" "$PREFIX/lib/wz"
install -m 0755 "$src/bin/wz" "$PREFIX/bin/wz"
for lib in "$src"/lib/wz/*.so; do
  [[ -e "$lib" ]] && install -m 0755 "$lib" "$PREFIX/lib/wz/"
done
install -d "$PREFIX/share/weizheng"
install -m 0644 "$src/agent/wz.md" "$PREFIX/share/weizheng/wz.md"
echo "installed $("$PREFIX/bin/wz" --version) -> $PREFIX/bin/wz"

if [[ -n "${WZ_NO_AGENT:-}" ]]; then :
elif [[ -d "$HOME/.claude" ]]; then
  install -d "$HOME/.claude/rules"
  install -m 0644 "$src/agent/wz.md" "$HOME/.claude/rules/wz.md"
  echo "Claude Code will use it in every project: ~/.claude/rules/wz.md"
else
  echo "other agents: add the text of $PREFIX/share/weizheng/wz.md to their instructions"
fi

case ":$PATH:" in
  *":$PREFIX/bin:"*) ;;
  *) echo "note: add $PREFIX/bin to PATH" ;;
esac
