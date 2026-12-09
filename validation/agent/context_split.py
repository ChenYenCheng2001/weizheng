"""Post hoc (2026-12-09, after round 20): where a run's context comes from, by what a call did: measuring, reading code, tests,
editing, the fixed prefix. Text rules on the commands; described only.
Context C = sum over requests of (input + cache read + cache write). What one request appends is re-sent by
every later request; it is split over that request's calls by the length of their results.
usage: context_split.py results-roundNN.transcripts...  (medians of each part's share, per task and arm)"""
import collections, glob, json, re, statistics as st, sys

KEYS = ("input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens")
MEASURE = re.compile(r"(^|[\s;&|(])wz(\.exe)?\s|cProfile|profile\b|hyperfine|timeit|perf_counter|time\.time\(|time\.monotonic|"
                     r"peakmem|py-spy|gprof|(^|[\s;&|])time\s|Measure-Command|python3?(\.exe)?\s+(-\S+\s+)*\S*bench\w*\.py")
TEST = re.compile(r"pytest|unittest|ctest|make\s+(test|check)|fuzz|(^|\s)(cmp|diff|sha256sum|md5sum)\s")
EDIT = re.compile(r"sed\s+-i|git\s+apply|(^|\s)patch\s|(^|\s)(cp|mv|tee)\s")
READ_CMDS = {"cat", "head", "tail", "sed", "grep", "rg", "find", "ls", "wc", "awk", "less", "type", "nl", "git", "tree", "file"}


def kind(name, inp):
    if name in ("Read", "Grep", "Glob", "LS", "NotebookRead"):
        return "read"
    if name in ("Edit", "Write", "MultiEdit", "NotebookEdit"):
        return "edit"
    if name.lower() in ("bash", "powershell"):
        c = re.sub(r'"?[A-Za-z]:./projects.wz-agent-runs[^"\s]*"?'.replace("./", "[/\\\\]").replace("s.w", "s[/\\\\]w"), "WS", inp.get("command", ""))
        if MEASURE.search(c):
            return "measure"
        if TEST.search(c):
            return "test"
        if EDIT.search(c):
            return "edit"
        segs = [re.sub(r"^(\w+=\S+\s+)+", "", x.strip()) for x in re.split(r"&&|\|\||;|\||\n", c)]
        words = [x.split()[0] for x in segs if x and x.split()[0] not in ("cd", "echo", "WS")]
        if words and all(w in READ_CMDS for w in words):
            return "read"
        return "other shell"
    return "other"


def run(path):
    reqs, by_id, kinds_of = [], {}, {}
    results = collections.defaultdict(int)  # tool_use_id -> chars
    order = []
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        msg = ev.get("message") or {}
        if ev.get("type") == "assistant" and msg.get("model") != "<synthetic>" and not ev.get("parent_tool_use_id"):
            if msg.get("id") not in by_id:
                by_id[msg.get("id")] = len(reqs)
                u = msg.get("usage") or {}
                reqs.append({"P": sum(u.get(k, 0) or 0 for k in KEYS), "calls": []})
            r = reqs[by_id[msg.get("id")]]
            for c in msg.get("content") or []:
                if isinstance(c, dict) and c.get("type") == "tool_use":
                    r["calls"].append(c["id"])
                    kinds_of[c["id"]] = kind(c.get("name", ""), c.get("input") or {})
        elif ev.get("type") == "user":
            for c in msg.get("content") or [] if isinstance(msg.get("content"), list) else []:
                if isinstance(c, dict) and c.get("type") == "tool_result":
                    b = c.get("content")
                    results[c.get("tool_use_id")] += len(b if isinstance(b, str) else json.dumps(b))
    n = len(reqs)
    if n < 2:
        return None
    share = collections.Counter()
    share["fixed prefix"] = reqs[0]["P"] * n
    for i in range(n - 1):
        added = max(reqs[i + 1]["P"] - reqs[i]["P"], 0)
        carried = added * (n - 1 - i)
        calls = reqs[i]["calls"]
        lens = [results.get(c, 0) + 200 for c in calls]  # +200: the call itself and the model's text
        if not calls:
            share["model text"] += carried
            continue
        for c, l in zip(calls, lens):
            share[kinds_of[c]] += carried * l / sum(lens)
    total = sum(r["P"] for r in reqs)
    return total, share


def main():
    for d in sys.argv[1:]:
        groups = collections.defaultdict(list)
        for f in glob.glob(d + "/*.jsonl"):
            m = re.match(r"([a-z]+)-(baseline|wz[a-z]*|hyperfine[a-z0-9]*)-", f.replace("\\", "/").split("/")[-1])
            if not m:
                continue
            r = run(f)
            if r:
                groups[(m.group(1), m.group(2))].append(r)
        print(d.split("/")[-1])
        for (task, arm), rs in sorted(groups.items()):
            tot = st.median(t for t, _ in rs)
            ks = ["fixed prefix", "read", "measure", "test", "edit", "other shell", "model text", "other"]
            frac = {k: st.median(s[k] / t for t, s in rs) for k in ks}
            print(f"  {task:9s} {arm:9s} n={len(rs):2d} context {tot/1e3:6.0f}k | " +
                  " ".join(f"{k} {frac[k]*100:4.0f}%" for k in ks if frac[k] >= 0.005))
main()
