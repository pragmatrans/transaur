/* Транзауральне крос-канальне гасіння.
 *
 * Рекурсивна крос-канальна мережа: у буфер затримки пишемо ВИХІД.
 *
 * y_L[n] = x_L[n] - g * lowpass(y_R[n - d])
 * y_R[n] = x_R[n] - g * lowpass(y_L[n - d])
 *
 * lowpass — one-pole зі зрізом fc. One-pole має власну групову затримку
 * p/(1-p) семплів (p = 1 - a), тому відлік для гасіння береться на цю
 * величину раніший: інакше компенсація приходить у вухо пізніше за
 * просочування і замість гасіння дає лише кілька дБ.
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
    /* one-pole: a = 1 - exp(-2*pi*fc/sr) */
    st->a = 1.0f - (float)exp(-2.0 * TRANSAUR_PI * (double)fc / (double)sample_rate);

    st->buf_l = (float *)calloc((size_t)delay, sizeof(float));
    st->buf_r = (float *)calloc((size_t)delay, sizeof(float));
    if (!st->buf_l || !st->buf_r) {
        free(st->buf_l);
        free(st->buf_r);
        st->buf_l = st->buf_r = NULL;
        return -1;
    }
    return 0;
}

void transaur_reset(transaur_t *st) {
    if (!st || !st->buf_l || !st->buf_r) return;
    memset(st->buf_l, 0, (size_t)st->delay * sizeof(float));
    memset(st->buf_r, 0, (size_t)st->delay * sizeof(float));
    st->pos = 0;
    st->lp_l = st->lp_r = 0.0f;
}

void transaur_free(transaur_t *st) {
    if (!st) return;
    free(st->buf_l);
    free(st->buf_r);
    st->buf_l = st->buf_r = NULL;
}

void transaur_process(transaur_t *st, const float *in, float *out, int frames) {
    if (!st || !st->buf_l || !st->buf_r || !in || !out) return;

    /* g == 0: тотожне перетворення (значення з [-1,1] проходять біт-у-біт) */
    if (st->g <= 0.0f) {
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

    /* групова затримка one-pole: p/(1-p) семплів, p = 1 - a */
    const float p = 1.0f - a;
    int back = (int)(p / a + 0.5f);
    if (back < 0) back = 0;
    if (back > d - 1) back = d - 1;
    int ri = pos + back;
    while (ri >= d) ri -= d;

    for (int i = 0; i < frames; i++) {
        const float xl = limit(in[2 * i]);
        const float xr = limit(in[2 * i + 1]);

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
