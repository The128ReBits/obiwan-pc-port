"""Mutation check for the --digest equivalence test of tests/perf_offline.

For each named mutation: patch one string in a renderer source file, build
.build/perf_mut.exe with perf.exe's flags and put the file back (checked by
SHA-256). The mutant is then checked three ways: its DIGESTS line against
the normal build's, --selftest-opt (0.5.0's fast paths against the code they
replace) and --cases. A mutation none of them sees is reported as NOT
DETECTED.

No game binary is involved: perf.exe links the renderer source with stubs.

    python -I mutate.py <xboxrecomp tree> [name ...]
"""
import hashlib
import os
import re
import subprocess
import sys

EXEC = "src/kernel/gpu_tt/kernel/nv2a_pb_exec.c"
SW3D = "src/kernel/gpu_tt/kernel/nv2a_sw3d.inc"
D3D = "src/kernel/gpu_tt/kernel/nv2a_d3d11.inc"
D3DVP = "src/kernel/gpu_tt/kernel/nv2a_d3d11_vp.inc"

MUTATIONS = {
    # change 1: the not_mine shortcut placed before the s_ffr mirror
    "sw3d_skip_before_ffr": (SW3D,
        "        s_ffr[method / 4] = param;\r\n        if (not_mine[method / 4] && !(method & 3)) return 0;",
        "        if (not_mine[method / 4] && !(method & 3)) return 0;\r\n        s_ffr[method / 4] = param;"),
    # change 2: the vertex-array path without the offset's DMA resolution
    "vtx_no_resolve": (EXEC,
        "s_gpu.attr[i].offset = dma_resolve(param);",
        "s_gpu.attr[i].offset = param;"),
    # change 2: the vertex-array path without the change note (no flush, no s_mlast)
    "vtx_no_note": (EXEC,
        "&& pb_note_change1(0, method, param)) {",
        "&& 0) {"),
    # change 2: the vertex-array path with a wrong stride
    "vtx_stride": (EXEC,
        "                a->stride = (param >> 8)  & 0xFF;",
        "                a->stride = ((param >> 8) & 0xFF) + 4;"),
    # change 2: the vertex-array path without the s_ffr mirror
    "vtx_no_ffr": (EXEC,
        "            s_ffr[mi] = param;\r\n",
        ""),
    # 0.5.0 VP_DECODE_GEN: a program write that does not bump the generation
    "vp_gen_no_bump": (SW3D,
        "if (s_3d.prog[s_3d.load_slot][s_3d.load_word] != param) s_vp_prog_wgen++;",
        ""),
    # 0.5.0 EXPAND_SIMD: the odd strip triangle with b and d swapped
    "expand_strip_order": (D3D,
        "_MM_SHUFFLE(3, 3, 3, 1));",
        "_MM_SHUFFLE(3, 3, 1, 3));"),
    # 0.5.0 EXPAND_SIMD: the last strip triangle of an odd count dropped
    "expand_strip_tail": (D3D,
        "if (i + 2 < n) { d[k] = x[i] + delta;",
        "if (0) { d[k] = x[i] + delta;"),
    # 0.5.0 HWVP_MEMO: a remembered entry taken without checking the
    # program generation (a program rewritten in place keeps its old shader)
    "hwvp_memo_wgen": (D3DVP,
        "if (e && g_hwvp_memo[m].wgen == s_vpd_wgen && g_hwvp_memo[m].start == s_vpd_start &&",
        "if (e && g_hwvp_memo[m].start == s_vpd_start &&"),
    # 0.5.0 HWVP_MEMO: ... or without checking the input arrangement
    "hwvp_memo_packed": (D3DVP,
        "g_hwvp_memo[m].len == s_vpd_len && g_hwvp_memo[m].packed == packed_inputs) {",
        "g_hwvp_memo[m].len == s_vpd_len) {"),
    # 0.5.0 TEX_USE_INDEX: lookups that probe a different sequence from inserts
    "texuse_probe": (EXEC,
        "        h = (h + 1u) & (PB_TEX_USE_SLOTS - 1u);",
        "        h = (h + 3u) & (PB_TEX_USE_SLOTS - 1u);"),
}

ARGS = ["hardware", "--frames", "4", "--warm", "1", "--digest", "--label", "digest"]


def digests(exe, cwd):
    """The DIGESTS fields, or the exit code when the run ends without them."""
    p = subprocess.run([exe] + ARGS, capture_output=True, text=True, cwd=cwd)
    for line in p.stdout.splitlines():
        if line.startswith("DIGESTS "):
            return dict(re.findall(r"(\w+)=(\S+)", line))
    return p.returncode & 0xFFFFFFFF


def build_mutant(perf_dir):
    bat = os.path.join(perf_dir, ".build", "mut_build.cmd")
    with open(bat, "w", newline="\r\n") as f:
        f.write('@echo off\n'
                'cd /d "%~dp0.."\n'
                'call "%ProgramFiles(x86)%\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\n'
                'set "SRC=..\\..\\src"\n'
                'cl /nologo /std:c11 /O2 /Gy /Gw /utf-8 /W1 /Zi /I"%SRC%" /I"%SRC%\\kernel" /I"%SRC%\\kernel\\gpu_tt\\compat" '
                '/Fd:".build\\perf_mut.pdb" /Fo:".build\\perf_mut.obj" /Fe:".build\\perf_mut.exe" perf.c '
                '/link /debug /opt:ref d3d11.lib dxgi.lib dxguid.lib user32.lib dbghelp.lib >".build\\mut_build.log" 2>&1\n')
    r = subprocess.run(["cmd", "/c", bat], cwd=perf_dir)
    os.remove(bat)
    return r.returncode == 0


def main():
    tree = os.path.abspath(sys.argv[1])
    names = sys.argv[2:] or list(MUTATIONS)
    perf_dir = os.path.join(tree, "tests", "perf_offline")
    ref = digests(os.path.join(perf_dir, ".build", "perf.exe"), perf_dir)
    if not isinstance(ref, dict):
        raise SystemExit("no DIGESTS line from perf.exe (exit 0x%08X)" % ref)
    print("reference:", " ".join("%s=%s" % kv for kv in ref.items() if kv[0] not in ("label", "device", "frames")))
    missed = 0
    for name in names:
        rel, old, new = MUTATIONS[name]
        path = os.path.join(tree, rel)
        orig = open(path, "rb").read()
        sha = hashlib.sha256(orig).hexdigest()
        if orig.count(old.encode()) != 1:
            print("%-22s SETUP ERROR: the text to mutate is not there exactly once" % name)
            missed += 1
            continue
        try:
            open(path, "wb").write(orig.replace(old.encode(), new.encode()))
            ok = build_mutant(perf_dir)
        finally:
            open(path, "wb").write(orig)
            assert hashlib.sha256(open(path, "rb").read()).hexdigest() == sha, "restore failed: " + path
        if not ok:
            print("%-22s BUILD FAILED (see .build/mut_build.log)" % name)
            missed += 1
            continue
        mut = os.path.join(perf_dir, ".build", "perf_mut.exe")
        seen = []
        got = digests(mut, perf_dir)
        if not isinstance(got, dict):
            # The mutant ends without a digest (e.g. 0xC0000005 reading an
            # unresolved guest address): the harness fails, so it is seen.
            seen.append("digest run fails (exit 0x%08X)" % got)
        else:
            diff = [k for k in ("image", "draws", "uploads", "state", "calls") if got.get(k) != ref.get(k)]
            if diff:
                seen.append("digest " + ", ".join("%s %s" % (k, got[k]) for k in diff))
        # --selftest-opt compares 0.5.0's fast paths with the code they replace;
        # --cases checks every case's picture.
        st = subprocess.run([mut, "warp", "--selftest-opt"], capture_output=True, text=True, cwd=perf_dir)
        if st.returncode:
            seen.append("selftest")
        cs = subprocess.run([mut, "hardware", "--cases"], capture_output=True, text=True, cwd=perf_dir)
        bad = [l for l in cs.stdout.splitlines()
               if (l.startswith("FAIL ") or l.startswith("WARN ")) and not re.match(r"FAIL case [lp]_", l)]
        if bad or "CASES " not in cs.stdout:
            seen.append("cases (%d)" % len(bad))
        if seen:
            print("%-22s DETECTED: %s" % (name, "; ".join(seen)))
        else:
            print("%-22s NOT DETECTED" % name)
            missed += 1
    for ext in ("exe", "obj", "pdb", "ilk"):
        p = os.path.join(perf_dir, ".build", "perf_mut." + ext)
        if os.path.exists(p):
            os.remove(p)
    log = os.path.join(perf_dir, ".build", "mut_build.log")
    if os.path.exists(log) and not missed:
        os.remove(log)
    sys.exit(1 if missed else 0)


if __name__ == "__main__":
    main()
