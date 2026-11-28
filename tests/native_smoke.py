"""Verify CLI and MCP against the same native target."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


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
