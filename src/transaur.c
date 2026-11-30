/* Транзауральне крос-канальне гасіння + опційна бінауральна згортка (HRIR).
 *
 * Порядок: спершу HRIR-рендеринг (якщо ввімкнено), потім рекурсивна
 * крос-канальна мережа. Інакше гасіння працювало б зі «старим» сигналом.
 *
 * Мережа: у буфер затримки пишемо ВИХІД.
 *   y_L[n] = x_L[n] - g * lowpass(y_R[n - d])
 *   y_R[n] = x_R[n] - g * lowpass(y_L[n - d])
 *
 * lowpass — one-pole зі зрізом fc. One-pole має власну групову затримку
 * p/(1-p) семплів (p = 1 - a), тому відлік для гасіння береться на цю
 * величину раніший: інакше компенсація приходить у вухо пізніше за
 * просочування і замість гасіння дає лише кілька дБ.
 *
 * HRIR-шар: кожен вхідний канал згортається з IR «свого» вуха для вибраного
 * напрямку (пряма згортка, 128 тапів, без FFT). Крос-канальні члени не
 * додаються — це робота мережі нижче. Таблиця — статичний масив із
 * hrir_table.c (джерело й ліцензія — у шапці того файлу).
 */
#include "transaur.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TRANSAUR_PI 3.14159265358979323846

/* Жорсткий лімітер: |y| <= 1.0, NaN/Inf -> 0. */
static float limit(float v) {
    if (!isfinite(v)) return 0.0f;
    if (v > 1.0f) return 1.0f;
    if (v < -1.0f) return -1.0f;
    return v;
}

int transaur_init(transaur_t *st, int sample_rate, int delay, float g, float fc) {
    if (!st) return -1;
    if (delay < 4) delay = 4;
    if (delay > 32) delay = 32;
    if (g < 0.0f) g = 0.0f;
    if (g > 0.6f) g = 0.6f;
    if (fc < 200.0f) fc = 200.0f;
    if (fc > 3000.0f) fc = 3000.0f;

    st->sample_rate = sample_rate;
    st->delay = delay;
    st->g = g;
    st->fc = fc;
    st->pos = 0;
    st->lp_l = 0.0f;
    st->lp_r = 0.0f;
    st->hrir_mode = TRANSAUR_HRIR_OFF;
    st->hrir_az = 0;
    st->hrir_el = 0;
    st->hpos = 0;
    /* one-pole: a = 1 - exp(-2*pi*fc/sr) */
    st->a = 1.0f - (float)exp(-2.0 * TRANSAUR_PI * (double)fc / (double)sample_rate);

    st->buf_l = (float *)calloc((size_t)delay, sizeof(float));
    st->buf_r = (float *)calloc((size_t)delay, sizeof(float));
    st->hbuf = (float *)calloc(2 * (size_t)HRIR_TAPS, sizeof(float));
    if (!st->buf_l || !st->buf_r || !st->hbuf) {
        free(st->buf_l);
        free(st->buf_r);
        free(st->hbuf);
        st->buf_l = st->buf_r = st->hbuf = NULL;
        return -1;
    }
    return 0;
}

void transaur_reset(transaur_t *st) {
    if (!st || !st->buf_l || !st->buf_r || !st->hbuf) return;
    memset(st->buf_l, 0, (size_t)st->delay * sizeof(float));
    memset(st->buf_r, 0, (size_t)st->delay * sizeof(float));
    memset(st->hbuf, 0, 2 * (size_t)HRIR_TAPS * sizeof(float));
    st->pos = 0;
    st->hpos = 0;
    st->lp_l = st->lp_r = 0.0f;
}

void transaur_free(transaur_t *st) {
    if (!st) return;
    free(st->buf_l);
    free(st->buf_r);
    free(st->hbuf);
    st->buf_l = st->buf_r = st->hbuf = NULL;
}

int transaur_set_hrir(transaur_t *st, const char *spec) {
    if (!st || !spec) return -1;
    if (strcmp(spec, "off") == 0) {
        st->hrir_mode = TRANSAUR_HRIR_OFF;
        return 0;
    }
    if (strcmp(spec, "auto") == 0) {
        st->hrir_mode = TRANSAUR_HRIR_AUTO;
        st->hrir_az = 0;
        st->hrir_el = 0;
        return 0;
    }

    char *end = NULL;
    long az = strtol(spec, &end, 10);
    if (!end || *end != ':') return -1;
    long el = strtol(end + 1, &end, 10);
    if (!end || *end != '\0') return -1;
    if (az < -359 || az > 359) return -1;
    if (el < -90 || el > 90) return -1;

    az = ((az % 360) + 360) % 360;
    st->hrir_az = (int)(((az + 15) / 30) % HRIR_NAZ);
    st->hrir_el = (el >= 15) ? 1 : 0;
    st->hrir_mode = TRANSAUR_HRIR_ONE;
    return 0;
}

/* Бінауральна згортка одного кадру. xl/xr — вхід, ol/or — вихід (не лімітовані). */
static void hrir_frame(transaur_t *st, float xl, float xr, float *ol, float *orr) {
    float *hist = st->hbuf;
    const int p = st->hpos;
    hist[2 * p] = xl;
    hist[2 * p + 1] = xr;

    int dir[2];
    float gain[2];
    int nd = 1;
    if (st->hrir_mode == TRANSAUR_HRIR_AUTO) {
        dir[0] = (st->hrir_az + HRIR_NAZ - 1) % HRIR_NAZ;  /* -30° */
        dir[1] = (st->hrir_az + 1) % HRIR_NAZ;             /* +30° */
        gain[0] = gain[1] = 0.5f;
        nd = 2;
    } else {
        dir[0] = st->hrir_az;
        gain[0] = 1.0f;
    }

    float al = 0.0f, ar = 0.0f;
    for (int d = 0; d < nd; d++) {
        const float *hl = hrir_table[dir[d]][st->hrir_el][0];
        const float *hr = hrir_table[dir[d]][st->hrir_el][1];
        float sl = 0.0f, sr = 0.0f;
        int k = p;
        for (int t = 0; t < HRIR_TAPS; t++) {
            sl += hl[t] * hist[2 * k];
            sr += hr[t] * hist[2 * k + 1];
            if (--k < 0) k = HRIR_TAPS - 1;
        }
        al += gain[d] * sl;
        ar += gain[d] * sr;
    }

    if (++st->hpos == HRIR_TAPS) st->hpos = 0;
    *ol = al;
    *orr = ar;
}

void transaur_process(transaur_t *st, const float *in, float *out, int frames) {
    if (!st || !st->buf_l || !st->buf_r || !st->hbuf || !in || !out) return;

    /* Типовий шлях без обробки: g == 0 і HRIR вимкнено — байт-у-байт passthrough. */
    if (st->g <= 0.0f && st->hrir_mode == TRANSAUR_HRIR_OFF) {
        for (int i = 0; i < frames; i++) {
            out[2 * i] = limit(in[2 * i]);
            out[2 * i + 1] = limit(in[2 * i + 1]);
        }
        return;
    }

    const int d = st->delay;
    const float g = st->g, a = st->a;
    float lp_l = st->lp_l, lp_r = st->lp_r;
    int pos = st->pos;
    const int hrir_on = (st->hrir_mode != TRANSAUR_HRIR_OFF);

    /* групова затримка one-pole: p/(1-p) семплів, p = 1 - a */
    const float p = 1.0f - a;
    int back = (int)(p / a + 0.5f);
    if (back < 0) back = 0;
    if (back > d - 1) back = d - 1;
    int ri = pos + back;
    while (ri >= d) ri -= d;

    for (int i = 0; i < frames; i++) {
        float xl = limit(in[2 * i]);
        float xr = limit(in[2 * i + 1]);

        if (hrir_on) {
            float bl, br;
            hrir_frame(st, xl, xr, &bl, &br);
            xl = limit(bl);
            xr = limit(br);
        }

        /* ri вказує на вихід, порахований d-back кадрів тому */
        lp_l += a * (st->buf_r[ri] - lp_l);
        lp_r += a * (st->buf_l[ri] - lp_r);

        const float yl = limit(xl - g * lp_l);
        const float yr = limit(xr - g * lp_r);

        st->buf_l[pos] = yl;
        st->buf_r[pos] = yr;
        if (++pos == d) pos = 0;
        if (++ri == d) ri = 0;

        out[2 * i] = yl;
        out[2 * i + 1] = yr;
    }

    st->pos = pos;
    st->lp_l = lp_l;
    st->lp_r = lp_r;
}
