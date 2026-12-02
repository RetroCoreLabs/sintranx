/*
 * tekdraw.c - the native (.snx side) twin of TEKDRAW.PLNC.
 *
 * Same picture, same Taylor series for sin/cos, same rounding, same output:
 *   line 1: what a plain C cast does with 2.7 and -2.7 (truncates toward zero)
 *   then a table: point, figure start, F16 x y, F32 x y, Tek x y
 *   then the Tektronix 4010 stream: GS per figure, HiY LoY HiX LoX, US at the end.
 *
 * F16 = round(v * 16384), F32 = round(v * 65536), half up (floor(v*k + 0.5)).
 * Tek address = (F16 * 779 + 8192) / 16384, integer arithmetic.
 *
 * REAL_T is the host float type: double (IEEE 754 binary64, 53-bit significand) by
 * default, or float (binary32, 24-bit significand) with -DUSE_FLOAT. Neither is an ND
 * format: ND-500 double has 55 significant bits, ND-100 48-bit has 32, ND 32-bit has 23.
 *
 * Build: gcc -std=c11 -O0 -Wall -o tekdraw tekdraw.c
 *        gcc -std=c11 -O0 -Wall -DUSE_FLOAT -o tekdraw_f tekdraw.c
 * Run:   ./tekdraw > out.txt
 */
#include <stdint.h>
#include <stdio.h>

#ifdef USE_FLOAT
typedef float REAL_T;
#else
typedef double REAL_T;
#endif

#define MAXPT 60

static int32_t x16[MAXPT], y16[MAXPT], x32[MAXPT], y32[MAXPT];
static int fig[MAXPT];
static int n = 0;

static int32_t rnd(REAL_T v)
{
    REAL_T r = v + (REAL_T)0.5;
    int32_t t = (int32_t)r; /* C cast truncates toward zero */
    if ((REAL_T)t > r)
    {
        t = t - 1;
    }
    return t;
}

/* sin(x), -pi <= x <= pi, Taylor to x^15, Horner form - same steps as TEKDRAW.PLNC */
static REAL_T tsin(REAL_T x)
{
    REAL_T x2 = x * x;
    REAL_T s = (REAL_T)1.0 - x2 / (REAL_T)210.0;
    s = (REAL_T)1.0 - x2 / (REAL_T)156.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)110.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)72.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)42.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)20.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)6.0 * s;
    return x * s;
}

static REAL_T tcos(REAL_T x)
{
    REAL_T x2 = x * x;
    REAL_T s = (REAL_T)1.0 - x2 / (REAL_T)182.0;
    s = (REAL_T)1.0 - x2 / (REAL_T)132.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)90.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)56.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)30.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)12.0 * s;
    s = (REAL_T)1.0 - x2 / (REAL_T)2.0 * s;
    return s;
}

static void addpt(REAL_T x, REAL_T y, int nf)
{
    x16[n] = rnd(x * (REAL_T)16384.0);
    y16[n] = rnd(y * (REAL_T)16384.0);
    x32[n] = rnd(x * (REAL_T)65536.0);
    y32[n] = rnd(y * (REAL_T)65536.0);
    fig[n] = nf;
    n = n + 1;
}

static void ob(int c)
{
    putchar(c);
}

int main(void)
{
    REAL_T pi = (REAL_T)3.14159265358979;
    REAL_T z;
    REAL_T cx = (REAL_T)0.6;
    REAL_T cy = (REAL_T)0.5;
    REAL_T r = (REAL_T)0.25;
    int k;

    z = (REAL_T)2.7;
    printf("%6d", (int)(int32_t)z);
    z = (REAL_T)-2.7;
    printf("%6d\r\n", (int)(int32_t)z);

    addpt((REAL_T)0.1, (REAL_T)0.1, 1); /* square */
    addpt((REAL_T)0.4, (REAL_T)0.1, 0);
    addpt((REAL_T)0.4, (REAL_T)0.4, 0);
    addpt((REAL_T)0.1, (REAL_T)0.4, 0);
    addpt((REAL_T)0.1, (REAL_T)0.1, 0);
    addpt((REAL_T)0.05, (REAL_T)0.05, 1); /* diagonal */
    addpt((REAL_T)0.95, (REAL_T)0.95, 0);
    for (k = 0; k <= 36; k++) /* circle, 36 segments */
    {
        REAL_T a = (REAL_T)k * pi / (REAL_T)18.0;
        if (a > pi)
        {
            a = a - (REAL_T)2.0 * pi;
        }
        addpt(cx + r * tcos(a), cy + r * tsin(a), k == 0 ? 1 : 0);
    }

    for (k = 0; k < n; k++)
    {
        int tx = (int)((x16[k] * 779 + 8192) / 16384);
        int ty = (int)((y16[k] * 779 + 8192) / 16384);
        printf("%3d%2d%7d%7d%9d%9d%5d%5d\r\n", k, fig[k], (int)x16[k], (int)y16[k], (int)x32[k],
               (int)y32[k], tx, ty);
    }

    for (k = 0; k < n; k++)
    {
        int tx = (int)((x16[k] * 779 + 8192) / 16384);
        int ty = (int)((y16[k] * 779 + 8192) / 16384);
        if (fig[k] == 1)
        {
            ob(29); /* GS */
        }
        ob(32 + ty / 32);
        ob(96 + ty % 32);
        ob(32 + tx / 32);
        ob(64 + tx % 32);
    }
    ob(31); /* US */
    printf("\r\n");
    return 0;
}
