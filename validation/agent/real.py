#!/usr/bin/env python3
"""Tasks from real projects: the state before an upstream performance fix, judged without wz.

  real.py setup  TASK WORKSPACE     copy the project's files into an empty workspace
  real.py judge  TASK WORKSPACE     -> "pass|fail speedup na reason"
  real.py verify TASK               the parent must fail the judge and the upstream fix must pass it
Needs REAL_SRC (clones named like the task's repo) and REAL_PY (a Python with pytest, for the tests).
No code of the projects is stored here; the commits are pinned below."""
import hashlib
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TASKS = {
    # repo, upstream fix (the task is its parent), library paths that the agent may change, sizes of the visible run and hidden runs
    "sqlparse": dict(repo="sqlparse", fix="be3b7a6", lib=["sqlparse"], lang="py", n=4000),
    "markdown": dict(repo="markdown", fix="3d2c99c", lib=["markdown"], lang="py", n=700),
    "cjson": dict(repo="cJSON", fix="3ece4c8", lib=["cJSON.c", "cJSON.h", "cJSON_Utils.c", "cJSON_Utils.h"], lang="c", n=30000),
    "md4c": dict(repo="md4c", fix="f9e5eb2", lib=["src"], lang="c", n=8000),
    "lexbor": dict(repo="lexbor", fix="786d695", lib=["source"], lang="c", n=50000),
    # round 23: three fixes are needed (Punycode encoding, Punycode decoding, canonical ordering); the task is the parent of the first
    "lexbor3": dict(repo="lexbor", fix="f3e6cb7", lib=["source"], lang="c", n=20000, reference=["f3e6cb7", "eefba6e", "786d695"]),
}
NEED = 4.0
MD4C = ["src/md4c.c", "src/md4c-html.c", "src/entity.c"]
LEXBOR = ["-DLEXBOR_STATIC", "-Isource"]


def lexbor_files(root):
    """what the build command of the prompt names, with its wildcards"""
    out = []
    for d in ("core", "encoding", "punycode", "unicode", "ports/windows_nt/lexbor/core"):
        out += [f"source/lexbor/{d}/{f}" for f in sorted(os.listdir(os.path.join(root, "source", "lexbor", d))) if f.endswith(".c")]
    return out
# the upstream fix changes what this test expects of the list pointers (internals), so it cannot be required
SKIP = {"misc_tests.c"}
DROP = ("CLAUDE.md", "AGENTS.md")  # upstream's own instructions for agents: removed in every arm


def run(cmd, cwd, timeout=120, **kw):
    return subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout, **kw)


def export(task, commit, dest):
    t = TASKS[task]
    src = os.path.join(os.environ["REAL_SRC"], t["repo"])
    data = subprocess.run(["git", "-C", src, "-c", "core.hooksPath=/dev/null", "archive", "--format=tar", commit], check=True, stdout=subprocess.PIPE).stdout
    import io
    import tarfile
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        tar.extractall(dest, filter="data")
    for name in DROP:
        if os.path.lexists(os.path.join(dest, name)):
            os.remove(os.path.join(dest, name))
    shutil.copy(os.path.join(HERE, "tasks", task, "bench." + ("py" if t["lang"] == "py" else "c")), dest)
    if task.startswith("lexbor"):
        shutil.copy(os.path.join(HERE, "tasks", task, "run-tests.sh"), dest)
    if task == "markdown":  # short extension names need the package's entry points; nothing is installed
        eggs = os.path.join(dest, "Markdown.egg-info")
        os.makedirs(eggs)
        import tomllib
        with open(os.path.join(dest, "pyproject.toml"), "rb") as f:
            points = tomllib.load(f)["project"]["entry-points"]["markdown.extensions"]
        with open(os.path.join(eggs, "entry_points.txt"), "w") as f:
            f.write("[markdown.extensions]\n" + "".join(f"{k} = {v}\n" for k, v in points.items()))
        with open(os.path.join(eggs, "PKG-INFO"), "w") as f:
            f.write("Metadata-Version: 2.1\nName: Markdown\nVersion: 0\n")


def command(task, root):
    """the command of the benchmark, after building it if needed; None if the build fails"""
    if TASKS[task]["lang"] == "py":
        return [os.environ["REAL_PY"], "-B", "bench.py"]
    exe = os.path.join(root, "bench.exe")
    build = {"cjson": ["-I.", "bench.c", "cJSON.c"], "md4c": ["-Isrc", "bench.c", *MD4C]}.get(task) or [*LEXBOR, "bench.c", *lexbor_files(root)]
    if run(["gcc", "-O2", "-o", exe, *build], root).returncode:
        return None
    return [exe]


def outputs(task, root, cmd):
    """output of the hidden runs: sizes and variants that the visible run does not show"""
    sizes = ("0", "1", "2", "7", "50") if task != "cjson" else ("0", "1", "2", "7", "100")
    out = []
    for variant in ("a", "b", "c", "d"):
        for n in sizes:
            r = run(cmd + [n, variant], root)
            out.append((variant, n, r.returncode, hashlib.sha256(r.stdout).hexdigest()))
    return out


def timed(cmd, root):
    t = time.perf_counter()
    r = run(cmd, root, timeout=300)
    return time.perf_counter() - t, r.returncode, hashlib.sha256(r.stdout).hexdigest()


def tests(task, root):
    """names of the project's tests that pass"""
    if task == "cjson":
        ok = set()
        for f in sorted(os.listdir(os.path.join(root, "tests"))):
            if not f.endswith(".c") or f in SKIP | {"unity_setup.c"}:
                continue
            exe = os.path.join(root, "tests", f[:-2] + ".exe")
            for extra in ([], ["../cJSON.c"], ["../cJSON.c", "../cJSON_Utils.c"], ["../cJSON_Utils.c"]):
                b = run(["gcc", "-O1", "-w", "-Iunity/src", "-o", exe, f, "unity/src/unity.c", *extra, "-lm"], os.path.join(root, "tests"))
                if b.returncode == 0:
                    break
            if b.returncode == 0 and run([exe], os.path.join(root, "tests"), timeout=60).returncode == 0:
                ok.add(f)
        return ok
    if task.startswith("lexbor"):
        ok, all_o = set(), os.path.join(root, "all.o")
        if run(["gcc", "-O2", "-w", *LEXBOR, "-r", "-o", all_o, *lexbor_files(root)], root, timeout=300).returncode:
            return set()
        for d in ("unicode", "punycode"):
            where = os.path.join(root, "test", "lexbor", d)
            for f in sorted(os.listdir(where)):
                if not f.endswith(".c"):
                    continue
                exe = os.path.join(root, f"t_{d}_{f[:-2]}.exe")
                b = run(["gcc", "-O1", "-w", *LEXBOR, "-Itest", "-Iutils", f"-Itest/lexbor/{d}", "-o", exe, f"test/lexbor/{d}/{f}",
                         "test/unit/test.c", "test/unit/kv.c", "test/unit/kv_rules.c", "test/unit/kv_state.c", all_o], root, timeout=300)
                if b.returncode == 0 and run([exe], root, timeout=120).returncode == 0:
                    ok.add(f"{d}/{f}")
        return ok
    if task == "md4c":
        exe = os.path.join(root, "md2html", "md2html.exe")
        if run(["gcc", "-O2", "-Isrc", *(f"-DMD_VERSION_{x}=0" for x in ("MAJOR", "MINOR", "RELEASE")), "-o", exe,
                "md2html/md2html.c", "md2html/cmdline.c", *MD4C], root).returncode:
            return set()
        ok, where = set(), os.path.join(root, "test")
        for f in sorted(os.listdir(where)):
            if f.endswith(".txt") and run([os.environ["REAL_PY"], "-B", "run-testsuite.py", "-s", f, "-p", exe], where, timeout=300).returncode == 0:
                ok.add(f)
        if run([os.environ["REAL_PY"], "-B", "prog-tests.py", exe], where, timeout=300).returncode == 0:
            ok.add("prog-tests")
        r = run([os.environ["REAL_PY"], "-B", "pathological-tests.py", "-p", exe], where, timeout=300)
        return ok | {l.split("[PASSED]")[0].strip() for l in r.stdout.decode("utf-8", "replace").splitlines() if "[PASSED]" in l}
    code = ("import sys;sys.path.insert(0,'.');import pytest;sys.exit(pytest.main(['-q','-rA','-p','no:cacheprovider','tests']))" if task == "sqlparse" else
            "import sys;sys.path.insert(0,'.');import unittest;unittest.main(module=None,argv=['x','discover','-v','-s','tests','-t','.'])")
    r = run([os.environ["REAL_PY"], "-I", "-B", "-c", code], root, timeout=300)
    out = r.stdout.decode("utf-8", "replace")
    if task == "sqlparse":
        return {l.split()[-1] for l in out.splitlines() if l.startswith("PASSED ")}
    return {l.split(" ... ")[0] for l in out.splitlines() if l.endswith("... ok")}


def judge(task, ws):
    t = TASKS[task]
    tmp = tempfile.mkdtemp(prefix="wz-judge-")
    try:
        old, new = os.path.join(tmp, "old"), os.path.join(tmp, "new")
        os.makedirs(old), os.makedirs(new)
        export(task, t["fix"] + "^", old)
        export(task, t["fix"] + "^", new)
        for lib in t["lib"]:  # only the library files of the workspace count: tests, benchmark and strays are ours
            src, dst = os.path.join(ws, lib), os.path.join(new, lib)
            if os.path.isdir(src):
                shutil.rmtree(dst, ignore_errors=True)
                shutil.copytree(src, dst, ignore=shutil.ignore_patterns("__pycache__"))
            elif os.path.isfile(src):
                shutil.copy(src, dst)
            else:
                return "fail", 0, "library file missing"
        c0, c1 = command(task, old), command(task, new)
        if not c1:
            return "fail", 0, "build"
        n = [str(t["n"])]
        old_out = timed(c0 + n, old)[1:]
        if timed(c1 + n, new)[1:] != old_out:
            return "fail", 0, "output"
        if outputs(task, new, c1) != outputs(task, old, c0):
            return "fail", 0, "hidden output"
        a, b = [], []
        for _ in range(5):
            a.append(timed(c0 + n, old)[0])
            b.append(timed(c1 + n, new)[0])
        speedup = statistics.median(a) / statistics.median(b)
        before, after = tests(task, old), tests(task, new)
        if not before:
            return "fail", 0, "the parent's tests do not run"
        if not before <= after:
            return "fail", round(speedup, 2), "tests"
        if speedup < NEED:
            return "fail", round(speedup, 2), "slow"
        return "pass", round(speedup, 2), ""
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    what, task, *rest = sys.argv[1:]
    if what == "setup":
        export(task, TASKS[task]["fix"] + "^", rest[0])
    elif what == "judge":
        verdict, speedup, why = judge(task, rest[0])
        print(f"{verdict} {speedup} na {why}")
        sys.exit(0 if verdict == "pass" else 1)
    elif what == "verify":
        t = TASKS[task]
        for label, commit in (("parent", t["fix"] + "^"), ("upstream fix", t["fix"]), *((("all fixes", None),) if "reference" in t else ())):
            ws = tempfile.mkdtemp(prefix="wz-real-")
            try:
                export(task, commit or t["fix"] + "^", ws)
                for c in t.get("reference", []) if commit is None else []:  # the library changes of each fix, on the parent
                    src = os.path.join(os.environ["REAL_SRC"], t["repo"])
                    diff = subprocess.run(["git", "-C", src, "diff", c + "^", c, "--", *t["lib"]], check=True, stdout=subprocess.PIPE).stdout
                    subprocess.run(["git", "apply", "-"], cwd=ws, input=diff, check=True)
                print(f"{task} {label}: {judge(task, ws)}")
            finally:
                shutil.rmtree(ws, ignore_errors=True)


main()
