// luckfox-mic-check: the header microphone capture test. Reads raw S32_LE stereo at 16 kHz on stdin (arecord -t raw;
// the I2S MEMS mic is channel 0, 24 bits left-aligned) and passes only if channel 0 carries a live signal: not all
// zero, not stuck at one value, many distinct values, and an RMS level a working mic gives in a room (a quiet room
// is about -66 dBFS on this mic). Prints the level and PASS or FAIL. SPDX-License-Identifier: MIT
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    double lo = argc > 1 ? atof(argv[1]) : -90.0, hi = argc > 2 ? atof(argv[2]) : -6.0;
    int32_t fr[2];
    long n = 0, distinct = 0;
    double sum2 = 0, peak = 0;
    int32_t first = 0, last = 0;
    int have = 0;
    while (fread(fr, sizeof fr, 1, stdin) == 1) {
        double x = fr[0] / 2147483648.0;
        sum2 += x * x;
        if (fabs(x) > peak) peak = fabs(x);
        if (!have) { first = fr[0]; have = 1; }
        if (fr[0] != last) distinct++;
        last = fr[0];
        n++;
    }
    if (n < 16000) { printf("frames %ld: less than 1 s of audio\nFAIL\n", n); return 1; }
    double rms = 20 * log10(sqrt(sum2 / n) + 1e-12), pk = 20 * log10(peak + 1e-12);
    int ok = distinct > n / 100 && rms >= lo && rms <= hi;
    printf("frames %ld (%.1f s), channel 0 rms %.1f dBFS, peak %.1f dBFS, changes %ld, first %d; range %.0f..%.0f dBFS\n",
           n, n / 16000.0, rms, pk, distinct, first, lo, hi);
    puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
