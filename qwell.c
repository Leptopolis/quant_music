/* ============================================================
 *  qwell_transitions.c — сонификация РАЗРЕШЁННЫХ ПЕРЕХОДОВ
 *  в бесконечно глубокой одномерной потенциальной яме.
 *
 *  Вариант C:
 *      f_{m,n} = f0 * (m^2 - n^2),  m>n, (m-n) нечётно
 *      A_{m,n} ~ 8*m*n / (pi^2 * (m^2-n^2)^2)
 *
 *  Сборка:  gcc -O2 -Wall -o qwell qwell_transitions.c -lm
 *  Запуск:  ./qwell   ->  quantum_well_transitions.wav
 * ============================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>

#define SR       44100
#define F0       55     /* "первая" частота A2; все ноты кратны ей */
#define N_LEV    7          /* верхний уровень; даёт 12 переходов      */
#define DUR      0.35       /* базовая длительность ноты, с           */
#define GAP      0.03       /* пауза между нотами, с                  */
#define PI       3.14159265358979323846

typedef struct {
    int    m, n;
    double freq;            /* Гц */
    double amp;             /* |<m|x|n>| без множителя a */
} Trans;

/* ---------- буфер сэмплов ---------- */
static int16_t *buf = NULL;
static size_t   len = 0, cap = 0;

static void push(double s)
{
    if (len >= cap) {
        size_t nc = cap ? cap * 2 : 1024;
        buf = realloc(buf, nc * sizeof(int16_t));
        if (!buf) { perror("realloc"); exit(1); }
        cap = nc;
    }
    if (s >  1.0) s =  1.0;
    if (s < -1.0) s = -1.0;
    buf[len++] = (int16_t)(s * 32767.0);
}

/* ---------- синтез ноты ---------- */
static void note(double freq, double dur, double amp, int wave)
{
    int N  = (int)(SR * dur);
    int na = (int)(0.008 * SR);       /* attack  */
    int nr = (int)(0.080 * SR);       /* release */
    if (na > N) na = N;
    if (nr > N) nr = N;

    for (int i = 0; i < N; ++i) {
        double t = (double)i / SR;
        double w;

        switch (wave) {
        case 0:                                       /* синус */
            w = sin(2.0 * PI * freq * t);
            break;
        case 1: {                                     /* треугольник */
            double ph = fmod(freq * t, 1.0);
            w = 4.0 * fabs(ph - 0.5) - 1.0;
            break;
        }
        case 2:                                       /* колокол */
            w = ( sin(2*PI*freq*1.000*t)
                + 0.5*sin(2*PI*freq*2.756*t)
                + 0.3*sin(2*PI*freq*5.404*t) ) / 1.8;
            break;
        default:
            w = sin(2.0 * PI * freq * t);
        }

        double env;
        if      (i < na)      env = (double)i / na;
        else if (i >= N - nr) env = (double)(N - i) / nr;
        else                  env = 1.0;

        push(amp * env * w);
    }
}

static void rest(double dur)
{
    int N = (int)(SR * dur);
    for (int i = 0; i < N; ++i) push(0.0);
}

/* ---------- сортировка переходов по частоте ---------- */
static int cmp_freq(const void *a, const void *b)
{
    const Trans *A = (const Trans *)a;
    const Trans *B = (const Trans *)b;
    return (A->freq > B->freq) - (A->freq < B->freq);
}

/* ---------- нормализация ---------- */
static void normalize(void)
{
    double mx = 0.0;
    for (size_t i = 0; i < len; ++i) {
        double s = fabs((double)buf[i] / 32767.0);
        if (s > mx) mx = s;
    }
    if (mx < 1e-9) return;
    double k = 1.0 / (mx * 1.05);
    for (size_t i = 0; i < len; ++i)
        buf[i] = (int16_t)(buf[i] * k);
}

/* ---------- запись WAV (PCM 16 бит, моно) ---------- */
static void put32(FILE *f, uint32_t v)
{
    unsigned char b[4] = { v & 0xff, (v>>8)&0xff, (v>>16)&0xff, (v>>24)&0xff };
    fwrite(b, 1, 4, f);
}
static void put16(FILE *f, uint16_t v)
{
    unsigned char b[2] = { v & 0xff, (v>>8)&0xff };
    fwrite(b, 1, 2, f);
}

static void write_wav(const char *fn)
{
    FILE *f = fopen(fn, "wb");
    if (!f) { perror("fopen"); exit(1); }

    uint32_t data_size  = (uint32_t)(len * 2);
    uint32_t chunk_size = 36 + data_size;

    fwrite("RIFF", 1, 4, f);  put32(f, chunk_size);
    fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f);  put32(f, 16);
    put16(f, 1);              /* PCM         */
    put16(f, 1);              /* моно        */
    put32(f, SR);             /* sample rate */
    put32(f, SR * 2);         /* byte rate   */
    put16(f, 2);              /* block align */
    put16(f, 16);             /* bits/sample */
    fwrite("data", 1, 4, f);  put32(f, data_size);
    fwrite(buf, 2, len, f);
    fclose(f);
}

/* ============================================================ */
int main(void)
{
    /* --- 1. Собираем разрешённые переходы --- */
    Trans tr[256];
    int   cnt = 0;

    for (int m = 2; m <= N_LEV; ++m) {
        for (int n = 1; n < m; ++n) {
            if ((m - n) % 2 == 0) continue;      /* запрещено чётностью */

            double dE   = (double)(m*m - n*n);   /* всегда нечётное */
            double freq = F0 * dE;
            double amp  = 8.0 * m * n / (PI * PI * dE * dE);

            tr[cnt++] = (Trans){ m, n, freq, amp };
        }
    }

    /* --- 2. Сортируем по частоте: получаем мелодию "снизу вверх" --- */
    qsort(tr, cnt, sizeof(Trans), cmp_freq);

    /* --- 3. Нормировка амплитуд --- */
    double amax = 0.0;
    for (int i = 0; i < cnt; ++i)
        if (tr[i].amp > amax) amax = tr[i].amp;

    /* --- 4. Печатаем таблицу --- */
    printf("Разрешённые переходы E_m -> E_n  (Вариант C)\n");
    printf("------------------------------------------------\n");
    printf("%3s %3s %10s %10s %12s %8s\n",
           "m", "n", "dE (n^2)", "f (Hz)", "|<m|x|n>|", "rel.amp");
    printf("------------------------------------------------\n");
    for (int i = 0; i < cnt; ++i) {
        printf("%3d %3d %10d %10.1f %12.5f %8.3f\n",
               tr[i].m, tr[i].n,
               tr[i].m*tr[i].m - tr[i].n*tr[i].n,
               tr[i].freq, tr[i].amp, tr[i].amp / amax);
    }
    printf("------------------------------------------------\n");
    printf("Все частоты кратны f0 = %.1f Гц через НЕЧЁТНЫЕ гармоники\n",
           F0);
    printf("(свойство (m^2-n^2) при нечётном m-n).\n\n");

    /* --- 5. Синтез мелодии --- */
    for (int i = 0; i < cnt; ++i) {
        double rel = tr[i].amp / amax;                  /* 0..1 */
        double a   = 0.5 * pow(rel, 0.30);              /* компрессия громкости */
        double d   = DUR * pow(F0 * 3.0 / tr[i].freq, 0.15);
        if (d < 0.12) d = 0.12;

        note(tr[i].freq, d, a, 1);      /* 1 = треугольник  */
        rest(GAP);
    }

    /* --- 6. Экспорт --- */
    normalize();
    write_wav("quantum_well_transitions.wav");

    printf("OK: quantum_well_transitions.wav\n");
    printf("    сэмплов: %zu, длительность: %.2f с\n",
           len, (double)len / SR);

    free(buf);
    return 0;
}