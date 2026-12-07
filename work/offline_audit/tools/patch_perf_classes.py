import sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()


def rep(a, b):
    global s
    assert s.count(a) == 1, a[:60]
    s = s.replace(a, b)


rep('''static void ack_tick(void) { if ((++s_ack & 0xFFu) == 0) g_acks++; }
''', '''static void ack_tick(void) { if ((++s_ack & 0xFFu) == 0) g_acks++; }

/* --classes: inclusive time per method class (rdtsc around each call; it
 * adds its own cost, so the walk total of such a run is inflated). */
enum {
    MC_END, MC_BEGIN, MC_ARRAYS, MC_TEXTURE, MC_CONSTS, MC_PROGRAM, MC_INDEX, MC_INLINE,
    MC_STATE, MC_KEEP, MC_S_CONSTS, MC_S_INDEX, MC_S_INLINE, MC_N
};
static const char *const mc_name[MC_N] = {
    "end 0x17FC=0", "begin 0x17FC", "vertex arrays 0x1720-0x179F", "texture 0x1B00-0x1BFF",
    "const load 0x0B80/0x1EA4", "program 0x0B00/0x1E9C/0x1EA0", "index/draw-arrays 0x1800-0x1813",
    "inline 0x1818 (single)", "other state", "kept: note/scanout/flip+present",
    "stream: constants", "stream: indices", "stream: inline",
};
static int g_classes;
static unsigned long long mc_ticks[MC_N], mc_calls[MC_N];
static int mc_class(uint32_t method, uint32_t param)
{
    if (method == 0x17FC) return param ? MC_BEGIN : MC_END;
    if (method >= 0x1720 && method < 0x17A0) return MC_ARRAYS;
    if (method >= 0x1B00 && method < 0x1C00) return MC_TEXTURE;
    if ((method >= 0x0B80 && method < 0x0C00) || method == 0x1EA4) return MC_CONSTS;
    if ((method >= 0x0B00 && method < 0x0B80) || method == 0x1E9C || method == 0x1EA0) return MC_PROGRAM;
    if (method >= 0x1800 && method < 0x1814) return MC_INDEX;
    if (method == 0x1818) return MC_INLINE;
    return MC_STATE;
}
''')
rep('''    if (!keep) {
        tt_pb_exec_method(subch, method, param);
        return;
    }
    nv2a_gpu_tt_note(subch, method, param);''', '''    if (!keep) {
        if (g_classes) {
            unsigned long long t = __rdtsc();
            tt_pb_exec_method(subch, method, param);
            int k = mc_class(method, param);
            mc_ticks[k] += __rdtsc() - t;
            mc_calls[k]++;
        } else tt_pb_exec_method(subch, method, param);
        return;
    }
    unsigned long long kt = g_classes ? __rdtsc() : 0;
    nv2a_gpu_tt_note(subch, method, param);''')
rep('''        g_present_qpc += b.QuadPart - a.QuadPart;
    }
}
''', '''        g_present_qpc += b.QuadPart - a.QuadPart;
    }
    if (g_classes) { mc_ticks[MC_KEEP] += __rdtsc() - kt; mc_calls[MC_KEEP]++; }
}
''')
rep('''    if (!nv2a_gpu_tt_active() || !tt_pb_exec_stream(method, words, count, noninc)) return 0;''', '''    if (!nv2a_gpu_tt_active()) return 0;
    if (g_classes) {
        unsigned long long t = __rdtsc();
        int ok = tt_pb_exec_stream(method, words, count, noninc);
        int k = method == 0x1818 ? MC_S_INLINE : method >= 0x1800 ? MC_S_INDEX : MC_S_CONSTS;
        mc_ticks[k] += __rdtsc() - t;
        mc_calls[k]++;
        if (!ok) return 0;
    } else if (!tt_pb_exec_stream(method, words, count, noninc)) return 0;''')
rep('''        else if (!strcmp(argv[i], "--nowait")) wait_gpu = 0;''', '''        else if (!strcmp(argv[i], "--nowait")) wait_gpu = 0;
        else if (!strcmp(argv[i], "--classes")) g_classes = 1;''')
rep('''    _putenv("RECOMP_PERFRT=1");''', '''    if (!getenv("RECOMP_PERFRT")) _putenv("RECOMP_PERFRT=1");   /* RECOMP_PERFRT=0: timers' own cost */''')
rep('''            g_acks = 0;''', '''            g_acks = 0;
            memset(mc_ticks, 0, sizeof mc_ticks);
            memset(mc_calls, 0, sizeof mc_calls);''')
rep('''    printf("\\nflush and no-merge reasons''', '''    if (g_classes) {
        printf("\\nmethod classes (inclusive: nested renderer work counted in the class that triggered it):\\n");
        for (int i = 0; i < MC_N; ++i) {
            if (!mc_calls[i]) continue;
            double ms = (double)mc_ticks[i] * ms_per_tick / nf;
            printf("  %-34s %9.1f calls %8.3f ms %8.1f ns/call\\n", mc_name[i], (double)mc_calls[i] / nf, ms,
                   ms * 1e6 / ((double)mc_calls[i] / nf));
        }
    }
    printf("\\nflush and no-merge reasons''')
open(p, 'w', encoding='utf-8', newline='\n').write(s)
print("ok")
