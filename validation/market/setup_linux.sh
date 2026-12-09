#!/usr/bin/env bash
# The tools of the comparison on Linux, at the versions of the Windows run, in DIR/mkt. Needs g++, git, python3, curl.
#   validation/market/setup_linux.sh DIR
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
M=$1/mkt
mkdir -p "$M/bin" "$M/work" "$M/hfscripts"
g++ -O2 -o "$M/bin/workload_f" "$here/workload_f.cpp"
g++ -O2 -o "$M/bin/ref_linux" "$here/ref_linux.cpp"
v=2.0.0
curl -fsSL "https://github.com/sharkdp/hyperfine/releases/download/v$v/hyperfine-v$v-x86_64-unknown-linux-gnu.tar.gz" -o "$M/hf.tgz"
tar -xzf "$M/hf.tgz" -C "$M"
cp "$M/hyperfine-v$v-x86_64-unknown-linux-gnu/hyperfine" "$M/bin/hyperfine"
for f in welch_ttest.py plot_utils.py; do  # welch_ttest imports plot_utils
  curl -fsSL "https://raw.githubusercontent.com/sharkdp/hyperfine/v$v/scripts/$f" -o "$M/hfscripts/$f"
done
# Without python3-venv (Ubuntu's ensurepip), pip comes from its wheel on PyPI, checked against its hash.
if ! python3 -m venv "$M/venv" 2>/dev/null; then
  rm -rf "$M/venv" && python3 -m venv --without-pip "$M/venv"
  mkdir -p "$M/dl" && curl -fsSL -o "$M/dl/pip-24.3.1-py3-none-any.whl"     https://files.pythonhosted.org/packages/ef/7d/500c9ad20238fcfcb4cb9243eede163594d7020ce87bd9610c9e02771876/pip-24.3.1-py3-none-any.whl
  echo "3790624780082365f47549d032f3770eeb2b1e8bd1f7b2e02dace1afa361b4ed  $M/dl/pip-24.3.1-py3-none-any.whl" | sha256sum -c --quiet
  "$M/venv/bin/python" "$M/dl/pip-24.3.1-py3-none-any.whl/pip" install -q "$M/dl/pip-24.3.1-py3-none-any.whl"
fi
"$M/venv/bin/pip" install -q pyperf==2.11.0 asv==0.6.6 scipy numpy
rm -rf "$M/asvrepo" && cp -r "$here/asv" "$M/asvrepo"
git -C "$M/asvrepo" init -q
git -C "$M/asvrepo" -c user.name=m -c user.email=m@m add -A
git -C "$M/asvrepo" -c user.name=m -c user.email=m@m commit -qm A
git -C "$M/asvrepo" -c user.name=m -c user.email=m@m commit -q --allow-empty -m B
(cd "$M/asvrepo" && "$M/venv/bin/asv" machine --yes >/dev/null)
"$M/bin/hyperfine" --version
"$M/venv/bin/python" -m pyperf --version 2>/dev/null || "$M/venv/bin/python" -c "import pyperf; print('pyperf', pyperf.__version__)"
"$M/venv/bin/asv" --version
