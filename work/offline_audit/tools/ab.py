"""A/B two builds of the offline renderer harness (tests/perf_offline/perf.exe).

Runs A and B alternately, N times each, and compares the medians of their
RESULT lines. No game binary is involved: perf.exe links the renderer source
with stubs and replays a synthetic frame.

    python -I ab.py A.exe B.exe [--runs N] [-- perf args...]
"""
import os
import re
import statistics
import subprocess
import sys


def parse(out):
    for line in out.splitlines():
        if line.startswith("RESULT "):
            return {k: v for k, v in re.findall(r"(\w+)=(\S+)", line)}
    return None


def main():
    args = sys.argv[1:]
    extra = ["hardware", "--frames", "200", "--warm", "20"]
    if "--" in args:
        i = args.index("--")
        extra = args[i + 1:]
        args = args[:i]
    runs = 7
    if "--runs" in args:
        i = args.index("--runs")
        runs = int(args[i + 1])
        del args[i:i + 2]
    exes = [os.path.abspath(e) for e in args[:2]]
    res = {e: [] for e in exes}
    for r in range(runs):
        for e in (exes if r % 2 == 0 else exes[::-1]):
            p = subprocess.run([e] + extra, capture_output=True, text=True, cwd=os.path.dirname(e) or ".")
            d = parse(p.stdout)
            if d is None:
                print("no RESULT from", e, p.returncode)
                print(p.stdout[-2000:], p.stderr[-2000:])
                sys.exit(1)
            res[e].append(d)
    keys = ["walk_ms", "walk_med", "present_ms", "d3d_calls", "draw_calls", "submissions", "merged"]
    for e in exes:
        print(e)
        for k in keys:
            vals = [float(d[k]) for d in res[e]]
            print("  %-12s median %9.3f  min %9.3f  max %9.3f" % (k, statistics.median(vals), min(vals), max(vals)))
    a, b = exes
    ma = statistics.median(float(d["walk_med"]) for d in res[a])
    mb = statistics.median(float(d["walk_med"]) for d in res[b])
    print("walk_med: A %.3f  B %.3f  delta %+.3f ms (%+.1f%%)" % (ma, mb, mb - ma, 100.0 * (mb - ma) / ma))
    same = all(res[a][0][k] == res[b][0][k] for k in ("d3d_calls", "draw_calls", "submissions", "merged"))
    print("counters identical:", same)


if __name__ == "__main__":
    main()
