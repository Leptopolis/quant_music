/* ============================================================
 *  helplessness_pure.c — stereo, bright→dark, pain escalation
 *
 *  Сборка: gcc -O2 -Wall -Wextra -o helplessness_pure \
 *               helplessness_pure.c -lm
 *  Запуск: ./helplessness_pure  ->  helplessness_pure.wav (stereo)
 * ============================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

#define SR        44100
#define F1        110.0
#define PI        3.14159265358979323846
#define TOTAL_SEC 180.0

/* ---------- СТЕРЕО-БУФЕРЫ ---------- */
static double *mixL = NULL, *mixR = NULL;
static size_t  mix_len = 0, mix_cap = 0;

static void mix_reserve(size_t need)
{
    if (need > mix_cap) {
        size_t nc = mix_cap ? mix_cap : 4096;
        while (nc < need) nc <<= 1;
        size_t old = mix_cap;
        mixL = (double *)realloc(mixL, nc * sizeof(double));
        mixR = (double *)realloc(mixR, nc * sizeof(double));
        if (!mixL || !mixR) { perror("realloc"); exit(1); }
        for (size_t i = old; i < nc; ++i) { mixL[i] = 0.0; mixR[i] = 0.0; }
        mix_cap = nc;
    }
    if (need > mix_len) mix_len = need;
}

/* ============================================================
 *  СИНТЕЗ
 * ============================================================ */

/* tone — тон с глиссандо, вибрато, обертонами, ADSR, панорамой.
 *   pan ∈ [-1, +1], константная мощность:
 *     gL = sqrt(1 - pan),  gR = sqrt(1 + pan)
 *   при pan=0: L=R=s (2× мощности моно). */
static void tone(size_t start, double f0, double f1, double dur,
                 double amp, int nharm, double vib_depth, double vib_rate,
                 double attack, double release, double pan)
{
    size_t N = (size_t)(SR * dur);
    if (N < 64) return;
    mix_reserve(start + N);

    int na = (int)(attack * SR);
    int nr = (int)(release * SR);
    if ((size_t)na > N) na = N;
    if ((size_t)nr > N) nr = N;

    double fmax = (f0 > f1) ? f0 : f1;
    int use_h = nharm;
    for (int h = 1; h <= nharm; ++h)
        if (fmax * h > SR / 2.5) { use_h = h - 1; break; }
    if (use_h < 1) use_h = 1;

    double norm = 0.0;
    for (int h = 1; h <= use_h; ++h)
        norm += 1.0 / pow((double)h, 1.4);
    if (norm < 1e-9) norm = 1.0;

    double gL = sqrt(1.0 - pan);
    double gR = sqrt(1.0 + pan);

    double phase = 0.0;
    for (size_t i = 0; i < N; ++i) {
        double t = (double)i / SR;
        double u = t / dur;
        double f = f0 * pow(f1 / f0, u);
        f *= 1.0 + vib_depth * sin(2.0 * PI * vib_rate * t);
        phase += 2.0 * PI * f / SR;

        double w = 0.0;
        for (int h = 1; h <= use_h; ++h)
            w += (1.0 / pow((double)h, 1.4)) * sin(phase * h);
        w /= norm;

        double env;
        if (i < (size_t)na) env = (double)i / na;
        else if (i >= N - (size_t)nr) env = (double)(N - i) / nr;
        else env = 1.0;

        double s = amp * env * w;
        mixL[start + i] += s * gL;
        mixR[start + i] += s * gR;
    }
}

/* well — нулевая энергия, 110 Гц + биения + гармоники */
static void well(size_t start, size_t dur, double amp)
{
    mix_reserve(start + dur);
    for (size_t i = 0; i < dur; ++i) {
        double t = (double)i / SR;
        double s = 0.60 * sin(2.0 * PI * F1 * t)
                 + 0.35 * sin(2.0 * PI * F1 * 1.003 * t)
                 + 0.15 * sin(2.0 * PI * F1 * 2.0 * t)
                 + 0.08 * sin(2.0 * PI * F1 * 3.0 * t)
                 + 0.05 * sin(2.0 * PI * F1 * 4.0 * t);
        s *= 0.85 + 0.15 * sin(2.0 * PI * 0.05 * t);
        mixL[start + i] += amp * s;
        mixR[start + i] += amp * s;
    }
}

/* tension — «сжимающиеся стены», нарастает */
static void tension_drone(size_t start, size_t dur,
                          double a0, double a1)
{
    mix_reserve(start + dur);
    double f = F1 * 1.004;
    for (size_t i = 0; i < dur; ++i) {
        double t = (double)i / SR;
        double u = (double)i / dur;
        double amp = a0 + (a1 - a0) * u;
        double s = sin(2.0 * PI * f * t);
        s *= 0.80 + 0.20 * sin(2.0 * PI * 0.07 * t);
        mixL[start + i] += amp * s;
        mixR[start + i] += amp * s;
    }
}

/* sub_drone — саб-бас, нарастает к финалу */
static void sub_drone(size_t start, size_t dur, double a0, double a1)
{
    mix_reserve(start + dur);
    for (size_t i = 0; i < dur; ++i) {
        double t = (double)i / SR;
        double u = (double)i / dur;
        double amp = a0 + (a1 - a0) * u;
        double s = 0.50 * sin(2.0 * PI * 55.0 * t)
                 + 0.40 * sin(2.0 * PI * 40.0 * t)
                 + 0.30 * sin(2.0 * PI * 27.5 * t);
        s *= 0.85 + 0.15 * sin(2.0 * PI * 0.11 * t);
        mixL[start + i] += amp * s;
        mixR[start + i] += amp * s;
    }
}

/* air_noise — ВЧ-«воздух», угасает */
static void air_noise(size_t start, size_t dur, double a0, double a1)
{
    mix_reserve(start + dur);
    double prevL = 0.0, prevR = 0.0;
    for (size_t i = 0; i < dur; ++i) {
        double u = (double)i / dur;
        double amp = a0 + (a1 - a0) * u;
        double nL = ((double)rand() / RAND_MAX - 0.5) * 2.0;
        double nR = ((double)rand() / RAND_MAX - 0.5) * 2.0;
        double hpL = nL - prevL;
        double hpR = nR - prevR;
        prevL = nL; prevR = nR;
        mixL[start + i] += amp * 0.5 * hpL;
        mixR[start + i] += amp * 0.5 * hpR;
    }
}

/* noise_floor — тёмный шум-фон, нарастает */
static void noise_floor(size_t start, size_t dur, double a0, double a1)
{
    mix_reserve(start + dur);
    double lpL = 0.0, lpR = 0.0;
    double alpha = 1.0 - exp(-2.0 * PI * 500.0 / SR);
    for (size_t i = 0; i < dur; ++i) {
        double u = (double)i / dur;
        double amp = a0 + (a1 - a0) * u;
        double nL = ((double)rand() / RAND_MAX - 0.5) * 2.0;
        double nR = ((double)rand() / RAND_MAX - 0.5) * 2.0;
        lpL += alpha * (nL - lpL);
        lpR += alpha * (nR - lpR);
        mixL[start + i] += amp * lpL;
        mixR[start + i] += amp * lpR;
    }
}

/* attempt — восходящие уровни n=1..top_n.
 *   Ранние циклы — чистые синусы, поздние — плотные (8 гармоник).
 *   Небольшая панорама чередует ноты для стерео-ширины. */
static void attempt(size_t start, int top_n, double total_dur,
                    double amp_lo, double amp_hi, int cycle_idx)
{
    double step = total_dur / top_n;
    for (int n = 1; n <= top_n; ++n) {
        double f = F1 * n;
        double amp = (top_n > 1)
            ? amp_lo + (amp_hi - amp_lo) * (double)(n - 1) / (top_n - 1)
            : amp_lo;

        int nharm = 1 + (n + cycle_idx) / 2;
        if (nharm > 8) nharm = 8;
        if (cycle_idx == 0 && n < 4) nharm = 1;

        size_t p = start + (size_t)(SR * step * (n - 1));
        double vd = 0.002 + 0.0005 * n;
        double pan = ((n % 2) ? 0.15 : -0.15);

        tone(p, f, f * 1.015, step * 0.90, amp, nharm,
             vd, 5.5, 0.05, step * 0.15, pan);
    }
}

/* fall — каскад m→m−1 с эскалацией боли.
 *   pain=0: чисто; pain=7: полутоновый диссонанс, шум, плотность. */
static void fall(size_t start, int top_m, double total_dur,
                 double amp_lo, double amp_hi, int pain)
{
    int count = top_m - 1;
    if (count < 1) return;
    double step = total_dur / count;

    double dis_cents = pain * 15.0;
    double dis_ratio = pow(2.0, dis_cents / 1200.0);

    for (int k = 0; k < count; ++k) {
        int m = top_m - k;
        double f = F1 * (2.0 * m - 1.0);
        double amp = (count > 1)
            ? amp_lo + (amp_hi - amp_lo) * (double)k / (count - 1)
            : amp_lo;

        size_t p = start + (size_t)(SR * step * k);
        double pan = ((k % 2) ? -0.20 : 0.20);

        /* основной тон каскада */
        tone(p, f, f * 0.985, step * 1.05, amp, 3 + pain / 2,
             0.004, 6.5, 0.02, step * 0.25, pan);

        /* диссонирующий партнёр — растёт с болью */
        if (pain > 0) {
            double f_dis = f * dis_ratio;
            double amp_dis = amp * (pain / 7.0) * 0.8;
            tone(p, f_dis, f_dis * 0.985, step * 1.05, amp_dis, 2,
                 0.004, 7.3, 0.02, step * 0.25, -pan);
        }

        /* шумовая вставка — растёт с болью */
        if (pain > 0) {
            size_t nN = (size_t)(SR * step * 0.6);
            mix_reserve(p + nN);
            double namp = amp * (pain / 7.0) * 0.25;
            for (size_t j = 0; j < nN; ++j) {
                double t = (double)j / SR;
                double noise = ((double)rand() / RAND_MAX - 0.5) * 2.0;
                double env = exp(-t / 0.10);
                double s = namp * noise * env;
                mixL[p + j] += s;
                mixR[p + j] += s;
            }
        }
    }
}

/* impact — удар о дно. Саб-бас опускается с болью, шум длиннее. */
static void impact(size_t start, double amp, int pain)
{
    size_t N = (size_t)((0.6 + pain * 0.12) * SR);
    mix_reserve(start + N);

    double sub_f = 55.0 - pain * 3.0;
    for (size_t i = 0; i < N; ++i) {
        double t = (double)i / SR;
        double noise = ((double)rand() / RAND_MAX - 0.5) * 2.0;
        double env_n = exp(-t / (0.06 + pain * 0.015));
        double thump = sin(2.0 * PI * F1 * t) * exp(-t / 0.18);
        double sub   = sin(2.0 * PI * sub_f * t) * exp(-t / 0.35);
        double rumble = noise * exp(-t / 0.5) * 0.3 * (pain / 7.0);

        double s = 0.25 * noise * env_n + 0.55 * thump
                 + 0.40 * sub + rumble;
        if (t < 0.004) s *= t / 0.004;
        mixL[start + i] += amp * s;
        mixR[start + i] += amp * s;
    }
}

/* ============================================================
 *  ЭФФЕКТЫ
 * ============================================================ */

/* сатурация диапазона: y = tanh(x * drive) */
static void saturate_range(size_t start, size_t end, double drive)
{
    if (end > mix_len) end = mix_len;
    if (start >= end) return;
    for (size_t i = start; i < end; ++i) {
        mixL[i] = tanh(mixL[i] * drive);
        mixR[i] = tanh(mixR[i] * drive);
    }
}

/* 2-полюсный LP с экспоненциальным свипом: bright → dark */
static void darken_sweep(double fc_start, double fc_end)
{
    double yL1 = 0, yL2 = 0, yR1 = 0, yR2 = 0;
    for (size_t i = 0; i < mix_len; ++i) {
        double u = (double)i / mix_len;
        double fc = fc_start * pow(fc_end / fc_start, u);
        double alpha = 1.0 - exp(-2.0 * PI * fc / SR);
        yL1 += alpha * (mixL[i] - yL1);
        yL2 += alpha * (yL1 - yL2);
        yR1 += alpha * (mixR[i] - yR1);
        yR2 += alpha * (yR1 - yR2);
        mixL[i] = yL2;
        mixR[i] = yR2;
    }
}

/* стерео-эхо: разные длины линий для L и R */
static void echo_stereo(double msL, double msR, double fb, double wet)
{
    int DL = (int)(SR * msL / 1000.0);
    int DR = (int)(SR * msR / 1000.0);
    if (DL < 1 || DR < 1) return;
    double *lineL = (double *)calloc((size_t)DL, sizeof(double));
    double *lineR = (double *)calloc((size_t)DR, sizeof(double));
    if (!lineL || !lineR) { free(lineL); free(lineR); return; }
    int pL = 0, pR = 0;
    for (size_t i = 0; i < mix_len; ++i) {
        double inL = mixL[i], inR = mixR[i];
        double outL = lineL[pL], outR = lineR[pR];
        lineL[pL] = inL + fb * outL;
        lineR[pR] = inR + fb * outR;
        pL = (pL + 1) % DL;
        pR = (pR + 1) % DR;
        mixL[i] = inL + wet * outL;
        mixR[i] = inR + wet * outR;
    }
    free(lineL);
    free(lineR);
}

/* стерео Schroeder-ревербератор */
static void reverb_stereo(double wet, double fb, double ap_g)
{
    static const int cdelL[4] = { 1557, 1617, 1491, 1422 };
    static const int cdelR[4] = { 1563, 1623, 1497, 1428 };
    static const int adelL[2] = {  225,  556 };
    static const int adelR[2] = {  229,  561 };

    double *cbL[4], *cbR[4], *abL[2], *abR[2];
    int cpL[4] = {0,0,0,0}, cpR[4] = {0,0,0,0};
    int apL[2] = {0,0},     apR[2] = {0,0};

    for (int k = 0; k < 4; ++k) {
        cbL[k] = (double *)calloc((size_t)cdelL[k], sizeof(double));
        cbR[k] = (double *)calloc((size_t)cdelR[k], sizeof(double));
    }
    for (int k = 0; k < 2; ++k) {
        abL[k] = (double *)calloc((size_t)adelL[k], sizeof(double));
        abR[k] = (double *)calloc((size_t)adelR[k], sizeof(double));
    }

    for (size_t i = 0; i < mix_len; ++i) {
        double inL = mixL[i], inR = mixR[i];
        double sumL = 0.0, sumR = 0.0;

        for (int k = 0; k < 4; ++k) {
            double oL = cbL[k][cpL[k]];
            cbL[k][cpL[k]] = inL + fb * oL;
            cpL[k] = (cpL[k] + 1) % cdelL[k];
            sumL += oL;

            double oR = cbR[k][cpR[k]];
            cbR[k][cpR[k]] = inR + fb * oR;
            cpR[k] = (cpR[k] + 1) % cdelR[k];
            sumR += oR;
        }
        sumL *= 0.25; sumR *= 0.25;

        for (int k = 0; k < 2; ++k) {
            double v_oldL = abL[k][apL[k]];
            double v_newL = sumL + ap_g * v_oldL;
            abL[k][apL[k]] = v_newL;
            apL[k] = (apL[k] + 1) % adelL[k];
            sumL = -ap_g * v_newL + v_oldL;

            double v_oldR = abR[k][apR[k]];
            double v_newR = sumR + ap_g * v_oldR;
            abR[k][apR[k]] = v_newR;
            apR[k] = (apR[k] + 1) % adelR[k];
            sumR = -ap_g * v_newR + v_oldR;
        }

        mixL[i] = inL + wet * sumL;
        mixR[i] = inR + wet * sumR;
    }

    for (int k = 0; k < 4; ++k) { free(cbL[k]); free(cbR[k]); }
    for (int k = 0; k < 2; ++k) { free(abL[k]); free(abR[k]); }
}

/* мастер-сатурация: tanh(x * drive), поднимает тихое, ограничивает громкое */
static void master_saturate(double drive)
{
    for (size_t i = 0; i < mix_len; ++i) {
        mixL[i] = tanh(mixL[i] * drive);
        mixR[i] = tanh(mixR[i] * drive);
    }
}

static void normalize(void)
{
    double mx = 0.0;
    for (size_t i = 0; i < mix_len; ++i) {
        double sL = fabs(mixL[i]);
        double sR = fabs(mixR[i]);
        if (sL > mx) mx = sL;
        if (sR > mx) mx = sR;
    }
    if (mx < 1e-9) return;
    double k = 1.0 / (mx * 1.02);
    for (size_t i = 0; i < mix_len; ++i) {
        mixL[i] *= k;
        mixR[i] *= k;
    }
}

/* запись стерео WAV (PCM 16 бит) */
static void write_wav_stereo(const char *fn)
{
    FILE *f = fopen(fn, "wb");
    if (!f) { perror("fopen"); exit(1); }

    uint32_t ds = (uint32_t)(mix_len * 4);
    uint32_t cs = 36 + ds;
    uint32_t fl = 16;
    uint32_t sr = SR;
    uint32_t br = SR * 4;
    uint16_t fmt = 1, ch = 2, ba = 4, bp = 16;

    fwrite("RIFF", 1, 4, f);  fwrite(&cs, 4, 1, f);
    fwrite("WAVE", 1, 4, f);  fwrite("fmt ", 1, 4, f);
    fwrite(&fl, 4, 1, f);
    fwrite(&fmt, 2, 1, f);    fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f);     fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f);     fwrite(&bp, 2, 1, f);
    fwrite("data", 1, 4, f);  fwrite(&ds, 4, 1, f);

    for (size_t i = 0; i < mix_len; ++i) {
        double l = mixL[i], r = mixR[i];
        if (l >  1.0) l =  1.0;
        if (l < -1.0) l = -1.0;
        if (r >  1.0) r =  1.0;
        if (r < -1.0) r = -1.0;
        int16_t vl = (int16_t)(l * 32767.0);
        int16_t vr = (int16_t)(r * 32767.0);
        fwrite(&vl, 2, 1, f);
        fwrite(&vr, 2, 1, f);
    }
    fclose(f);
}

/* ============================================================ */
int main(void)
{
    srand(42);

    size_t total = (size_t)(TOTAL_SEC * SR);
    mix_reserve(total);
    mix_len = total;

    /* === 1. ДРОНЫ: яркое угасает, тёмное нарастает === */
    well(0, total, 0.12);
    tension_drone(0, total, 0.00, 0.13);
    sub_drone(0, total, 0.00, 0.20);         /* нарастает */
    air_noise(0, total, 0.06, 0.00);         /* угасает */
    noise_floor(0, total, 0.00, 0.25);       /* нарастает */

    /* === 2. ИНТРО === */
    tone((size_t)(10.0 * SR), 880.0, 880.0, 2.2, 0.15, 1,
         0.002, 5.0, 0.6, 1.2, 0.0);
    tone((size_t)(12.6 * SR), 880.0, 880.0, 1.4, 0.10, 1,
         0.002, 5.2, 0.4, 0.8, 0.0);

    /* === 3. ЦИКЛЫ: попытка → падение → удар === */
    struct Cycle {
        double t0; int top_n;
        double att_dur, fall_dur;
        double att_amp, fall_amp, imp_amp;
    } cycles[] = {
        {  14.0,  3,  6.0, 2.0, 0.20, 0.28, 0.18 },
        {  26.0,  4,  7.0, 3.0, 0.22, 0.32, 0.22 },
        {  40.0,  5,  8.0, 4.0, 0.25, 0.36, 0.26 },
        {  56.0,  6,  9.0, 5.0, 0.28, 0.40, 0.30 },
        {  74.0,  7, 10.0, 6.0, 0.31, 0.44, 0.34 },
        {  94.0,  8, 11.0, 7.0, 0.34, 0.48, 0.38 },
        { 116.0,  9, 12.0, 8.0, 0.37, 0.52, 0.42 },
        { 140.0, 10, 13.0, 9.0, 0.40, 0.56, 0.48 },
    };
    int nc = (int)(sizeof(cycles) / sizeof(cycles[0]));
    size_t collapse_start = (size_t)(162.5 * SR);

    for (int c = 0; c < nc; ++c) {
        int pain = c;

        size_t t = (size_t)(cycles[c].t0 * SR);

        attempt(t, cycles[c].top_n, cycles[c].att_dur,
                cycles[c].att_amp * 0.55, cycles[c].att_amp, c);
        t += (size_t)(cycles[c].att_dur * SR);

        size_t fall_start = t;
        fall(t, cycles[c].top_n, cycles[c].fall_dur,
             cycles[c].fall_amp * 0.65, cycles[c].fall_amp, pain);
        t += (size_t)(cycles[c].fall_dur * SR);

        size_t impact_start = t;
        impact(t, cycles[c].imp_amp, pain);

        /* сатурация fall+impact — нарастает с болью */
        if (pain >= 1) {
            size_t sat_end = impact_start
                           + (size_t)((0.6 + pain * 0.12) * SR);
            if (sat_end > collapse_start) sat_end = collapse_start;
            saturate_range(fall_start, sat_end, 1.0 + pain * 0.35);
        }
    }

    /* === 4. КОЛЛАПС: глиссандо 880 → 110 и суб-гул === */
    tone((size_t)(162.5 * SR), 880.0, F1, 7.0, 0.18, 2,
         0.004, 3.0, 1.5, 3.0, 0.0);
    tone((size_t)(164.0 * SR), 55.0, 55.0, 6.0, 0.12, 3,
         0.0, 0.0, 1.0, 3.0, 0.0);

    /* === 5. ФИНАЛЬНОЕ ЗАТУХАНИЕ (последние 2 с) === */
    {
        size_t fade = (size_t)(2.0 * SR);
        for (size_t i = 0; i < fade && i < mix_len; ++i) {
            size_t idx = mix_len - fade + i;
            double f = 1.0 - (double)i / fade;
            mixL[idx] *= f;
            mixR[idx] *= f;
        }
    }

    /* === 6. ЭФФЕКТЫ === */
    darken_sweep(18000.0, 500.0);           /* bright → dark */
    echo_stereo(250.0, 257.0, 0.30, 0.22);
    echo_stereo(480.0, 493.0, 0.45, 0.45);
    echo_stereo(750.0, 771.0, 0.30, 0.25);
    reverb_stereo(0.28, 0.78, 0.60);

    /* === 7. МАСТЕР-САТУРАЦИЯ И НОРМАЛИЗАЦИЯ === */
    normalize();
    master_saturate(1.5);
    normalize();

    write_wav_stereo("helplessness_pure.wav");

    printf("OK: helplessness_pure.wav (stereo)\n");
    printf("    длительность = %.1f с, сэмплов/канал = %zu\n",
           (double)mix_len / SR, mix_len);

    free(mixL);
    free(mixR);
    return 0;
}