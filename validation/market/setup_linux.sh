#!/usr/bin/env bash
# The tools of the comparison on Linux, at the versions of the Windows run, in DIR/mkt. Needs g++, git, python3-venv, curl.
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
curl -fsSL "https://raw.githubusercontent.com/sharkdp/hyperfine/v$v/scripts/welch_ttest.py" -o "$M/hfscripts/welch_ttest.py"
python3 -m venv "$M/venv"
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
