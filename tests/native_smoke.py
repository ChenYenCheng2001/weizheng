"""Verify CLI and MCP against the same native target."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def commands(wz, db, tmp):
    """Whatever a shell would start, and nothing it would not."""
    (tmp / "tool dir").mkdir()
    (tmp / "tool dir" / "greet.cmd").write_text("@echo [%~1] %2\n@exit /b 5\n")
    (tmp / "script").write_text("#!/usr/bin/env python\nimport sys\nprint('script', sys.argv[1])\n")
    env = dict(os.environ, PATH=f"{tmp / 'tool dir'}{os.pathsep}{Path(sys.executable).parent}{os.pathsep}{os.environ['PATH']}",
               SECRET="expanded")

    def run(*argv):
        r = subprocess.run([wz, "run", "--db", db, "--", *argv], cwd=tmp, env=env, text=True, capture_output=True, timeout=30)
        return r.returncode, r.stdout

    code, out = run("greet", "a b", "%SECRET% & echo injected")  # .cmd on PATH, found without its extension
    assert code == 5 and '[a b] "%SECRET% & echo injected"' in out and "expanded" not in out, (code, out)
    code, out = run("./script", "x y")
    assert code == 0 and "script x y" in out, (code, out)
    code, out = run("no-such-command")
    assert code == 127 and "command not found: no-such-command" in out, (code, out)
    # CreateProcess alone would prefer System32 to the caller's PATH.
    (tmp / "tool dir" / "where.cmd").write_text("@echo from PATH\n")
    code, out = run("where")
    assert code == 0 and "from PATH" in out, (code, out)


def folders(wz, tmp):
    project = tmp / "pröject"
    (project / ".git").mkdir(parents=True)
    (project / "a" / "b").mkdir(parents=True)
    target = [sys.executable, "-c", "print(1)"]
    env = {k: v for k, v in os.environ.items() if k != "WZ_DB"}

    def run(cwd, *opts):
        r = subprocess.run([wz, "run", *opts, "--", *target], cwd=cwd, env=env, text=True, capture_output=True, timeout=30,
                           encoding="utf-8")
        assert r.returncode == 0, (r.stdout, r.stderr)
        return r.stdout

    assert "verdict:" not in run(project, "--label", "base")
    assert "verdict:" in run(project)  # the same command again
    assert "stdout: identical" in run(project / "a" / "b", "--compare", "base")
    assert (project / ".wz" / "wz.db").exists() and not (project / "a" / "b" / ".wz").exists()
    assert (project / ".wz" / ".gitignore").read_text().strip() == "*"


def main():
    wz = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="wz smoke ") as tmp:
        db = str(Path(tmp) / "runs.db")
        target = [
            sys.executable, "-c",
            "import sys,time; buf=bytearray(16*1024*1024); "
            "buf[::4096]=b'x'*4096; sum(range(1500000)); "
            "print(sys.argv[1]); time.sleep(.05)",
            'space "quote" and backslash\\',
        ]

        def cli(verb, *args, code=0):
            result = subprocess.run([wz, verb, "--db", db, "--json", *args],
                                    text=True, capture_output=True, timeout=15)
            assert result.returncode == code, (result.stdout, result.stderr)
            return json.loads(result.stdout)

        run = cli("collect", "--cwd", tmp, "--repeat", "2", "--label", "baseline", "--", *target)
        assert run["status"] == "ok" and run["repeat"] == 2
        for metric, minimum in (("time.wall", .04), ("time.cpu", .001), ("memory.rss.peak", 16 * 1024**2)):
            trace = cli("query", "baseline", "--trace", metric)
            assert any(row["status"] == "ok" and row["value"] >= minimum for row in trace["observations"]), trace
        output = cli("query", "baseline", "--output")
        assert target[-1] in str(output), output
        assert cli("collect", "--", sys.executable, "-c", "raise SystemExit(7)", code=7)["status"] == "failed"
        assert cli("collect", "--timeout", "0.05", "--", sys.executable, "-c",
                   "import time; time.sleep(5)", code=124)["status"] == "timeout"
        assert cli("collect", "--", str(Path(tmp) / "missing.exe"), code=127)["status"] == "error"

        # Hot functions come from one more run that is not timed; a single run is executed once.
        log = Path(tmp) / "executions"
        for repeat, executions in (("3", 4), ("1", 1)):
            log.unlink(missing_ok=True)
            run = cli("collect", "--repeat", repeat, "--", sys.executable, "-c",
                      "import sys; open(sys.argv[1], 'a').write('x'); sum(range(3000000))", str(log))
            executions = executions if sys.platform != "darwin" else int(repeat)
            assert run["repeat"] == int(repeat) and len(log.read_text()) == executions, (run["repeat"], log.read_text())
            hot = run["summary"].get("hot")
            assert hot or sys.platform != "win32", run["summary"]
            assert ("timed while sampling" in str(run["summary"])) == (repeat == "1" and sys.platform != "darwin"), run["summary"]

        # --result: a file the program writes; JSON by value, and never "identical" for a file that is left over.
        out = Path(tmp) / "out.json"
        writer = [sys.executable, "-c", "import sys; open(sys.argv[1], 'w').write(sys.argv[2])", str(out)]
        for i, (text, extra, state) in enumerate((('{"loss": 0.5, "n": 3}', (), None), ('{"n": 3, "loss": 0.5}', (), "equal"),
                                                  ('{"n": 3, "loss": 0.50001}', ("--rtol", "1e-3"), "equal"),
                                                  ('{"n": 3, "loss": 0.9}', ("--rtol", "1e-3"), "differs"))):
            run = cli("collect", "--label", f"result{i}", "--result", str(out), *extra,
                      *(() if i == 0 else ("--compare", f"result{i - 1}")), "--", *writer, text)
            assert (run["diff"]["results"][0]["state"] if i else None) == state, (i, run.get("diff", {}).get("results"))
        left = cli("collect", "--result", str(out), "--compare", "result3", "--", sys.executable, "-c", "pass")
        assert left["diff"]["results"][0]["state"] == "unknown", left["diff"]["results"]

        # --tee: the program's bytes, once, and the report on stderr. --ignore-output: matching text does not count.
        tee = subprocess.run([wz, "run", "--db", db, "--tee", "--repeat", "2", "--", sys.executable, "-c",
                              "import sys; sys.stdout.buffer.write(b'a\\r\\nb\\n'); sys.stderr.write('oops')"],
                             capture_output=True, timeout=15)
        assert tee.stdout == b"a\r\nb\n" and tee.stderr.startswith(b"oops") and b"\ntime " in tee.stderr, tee
        timed = [sys.executable, "-c", "import time; print('sum 42 in', time.time_ns(), 'ns')"]
        for label, extra in (("timed", []), ("again", ["--compare", "timed"])):
            compared = cli("collect", "--label", label, "--ignore-output", "[0-9]+ ns", *extra, "--", *timed)
        assert compared["diff"]["output"]["stdout"]["state"] == "differs", compared["diff"]["output"]
        assert compared["diff"]["output"]["stdout"]["state_ignoring"] == "identical", compared["diff"]["output"]
        wrong = subprocess.run([wz, "query", "--db", db, "last", "--node", "process", "--sort", "kernel.time"],
                               text=True, capture_output=True, timeout=15)
        assert wrong.returncode == 1 and "cannot sort process nodes by 'kernel.time'" in wrong.stderr, wrong
        rules = subprocess.run([wz, "--rules"], text=True, capture_output=True, timeout=15).stdout
        assert rules == (Path(__file__).parent.parent / "agent" / "wz.md").read_text(encoding="utf-8"), rules

        if sys.platform == "win32":
            commands(wz, db, Path(tmp))
        folders(wz, Path(tmp))

        requests = [
            ("initialize", {}),
            ("tools/list", {}),
            ("tools/call", {"name": "collect", "arguments": {"command": target, "cwd": tmp, "label": "candidate"}}),
            ("tools/call", {"name": "query", "arguments": {"run": "candidate", "trace": "time.cpu"}}),
            ("tools/call", {"name": "diff", "arguments": {"a": "baseline", "b": "candidate"}}),
        ]
        payload = "".join(json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": params}) + "\n"
                          for i, (method, params) in enumerate(requests))
        server = subprocess.run([wz, "mcp", "--db", db], input=payload, text=True,
                                capture_output=True, timeout=15, check=True)
        replies = [json.loads(line) for line in server.stdout.splitlines()]
        assert len(replies) == len(requests)
        for reply in replies:
            assert "error" not in reply and not reply["result"].get("isError"), reply
        assert "run " in replies[2]["result"]["content"][0]["text"]
        assert "time.cpu" in replies[3]["result"]["content"][0]["text"]
        assert "verdict" in replies[4]["result"]["content"][0]["text"]
        assert cli("diff", "baseline", "candidate")["verdict"]


if __name__ == "__main__":
    main()
