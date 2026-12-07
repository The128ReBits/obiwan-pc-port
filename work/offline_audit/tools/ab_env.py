"""A/B one build of the offline renderer harness with RECOMP_FIX_ switches off (A) and on (B).

Same perf.exe, alternating A and B, N times each; compares the medians of their RESULT lines.
No game binary is involved: perf.exe links the renderer source with stubs and replays a
synthetic frame.

    python -I ab_env.py perf.exe FIX1,FIX2 [--runs N] [-- perf args...]

A runs with RECOMP_FIX_<FIX>=0 for every listed switch, B with them at 1 (the default).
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
    runs = 9
    if "--runs" in args:
        i = args.index("--runs")
        runs = int(args[i + 1])
        del args[i:i + 2]
    exe = os.path.abspath(args[0])
    fixes = [f for f in args[1].split(",") if f]
    envs = {}
    for name, val in (("A (off)", "0"), ("B (on)", "1")):
        e = dict(os.environ)
        for f in fixes:
            e["RECOMP_FIX_" + f] = val
        envs[name] = e
    res = {n: [] for n in envs}
    order = list(envs)
    for r in range(runs):
        for n in (order if r % 2 == 0 else order[::-1]):
            p = subprocess.run([exe] + extra, capture_output=True, text=True, cwd=os.path.dirname(exe), env=envs[n])
            d = parse(p.stdout)
            if d is None:
                print("no RESULT for", n, p.returncode)
                print(p.stdout[-2000:], p.stderr[-2000:])
                sys.exit(1)
            res[n].append(d)
    print("exe", exe)
    print("switches", ", ".join("RECOMP_FIX_" + f for f in fixes), "| args", " ".join(extra), "| runs", runs)
    keys = ["walk_ms", "walk_med", "present_ms", "gpu_ms", "d3d_calls", "draw_calls", "submissions", "merged"]
    for n in order:
        print(n)
        for k in keys:
            vals = [float(d[k]) for d in res[n]]
            print("  %-12s median %9.3f  min %9.3f  max %9.3f" % (k, statistics.median(vals), min(vals), max(vals)))
    a, b = order
    ma = statistics.median(float(d["walk_med"]) for d in res[a])
    mb = statistics.median(float(d["walk_med"]) for d in res[b])
    print("walk_med: A %.3f  B %.3f  delta %+.3f ms (%+.1f%%)" % (ma, mb, mb - ma, 100.0 * (mb - ma) / ma))
    same = all(res[a][0][k] == res[b][0][k] for k in ("d3d_calls", "draw_calls", "submissions", "merged"))
    print("counters identical:", same)


if __name__ == "__main__":
    main()
