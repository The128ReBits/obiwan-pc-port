/* recomp_fp_round24 was split into an inlined in-range case and an
 * out-of-line recomp_fp_round24_wide (2026-12-07). It must return, bit for
 * bit, what the single function returned. round24_before is that function. */
#include "recomp_types.h"
#include <float.h>
#include <stdio.h>
#include <string.h>

static double round24_before(double x) {
    double ax = fabs(x);
    int e;
    if ((ax <= 3.4028234663852886e38 && ax >= 1.1754943508222875e-38) || ax == 0.0
        || x != x || ax == INFINITY)
        return (double)(float)x;
    x = frexp(x, &e);
    return ldexp((double)(float)x, e);
}

static uint64_t bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static double from_bits(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }

static int same(double a, double b) {
    if (a != a && b != b) return 1;        /* any NaN matches any NaN */
    return bits(a) == bits(b);
}

static unsigned long long s_fail;
static void check(double x) {
    double a = round24_before(x), b = recomp_fp_round24(x);
    if (!same(a, b) && s_fail++ < 10)
        printf("FAIL x=%a before=%a after=%a\n", x, a, b);
}

int main(void) {
    static const double edge[] = {
        0.0, 1.0, 3.4028234663852886e38, 1.1754943508222875e-38, 3.4028235677973366e38,
        3.4028234663852886e38 * 1.0000000001, 1.1754943508222875e-38 * 0.9999999999,
        1.401298464324817e-45, 4.9406564584124654e-324, 2.2250738585072014e-308,
        1.7976931348623157e308, 1e300, 1e-300, 96.0 * (double)(1.0f / 255.0f), 0.1, 1.0 / 3.0,
    };
    unsigned long long n = 0;
    for (size_t i = 0; i < sizeof edge / sizeof edge[0]; i++) {
        check(edge[i]); check(-edge[i]); n += 2;
        uint64_t u = bits(edge[i]);
        for (int d = -64; d <= 64; d++) { check(from_bits(u + (uint64_t)(int64_t)d)); n++; }
    }
    check(INFINITY); check(-INFINITY); check(NAN); check(-NAN); n += 4;
    /* Every exponent, with random significands, then raw random bit patterns. */
    uint64_t s = 0x9E3779B97F4A7C15ull;
    for (uint64_t ex = 0; ex < 2048; ex++)
        for (int k = 0; k < 2000; k++) {
            s ^= s << 13; s ^= s >> 7; s ^= s << 17;
            check(from_bits((ex << 52) | (s & 0x800FFFFFFFFFFFFFull)));
            n++;
        }
    for (int k = 0; k < 20000000; k++) {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        check(from_bits(s));
        n++;
    }
    printf("%llu valores, %llu distintos\n", n, s_fail);
    if (s_fail) return 1;
    puts("ok");
    return 0;
}
