/* Транзауральне крос-канальне гасіння. ЗАГОТОВКА — дописати реалізацію.
 *
 * y_L[n] = x_L[n] - g * lowpass(x_R[n - d])
 * y_R[n] = x_R[n] - g * lowpass(x_L[n - d])
 */
#include "transaur.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int transaur_init(transaur_t *st, int sample_rate, int delay, float g, float fc) {
    if (!st) return -1;
    if (delay < 4) delay = 4;
    if (delay > 32) delay = 32;
    if (g < 0.0f) g = 0.0f;
    if (g > 1.0f) g = 1.0f;
    if (fc < 200.0f) fc = 200.0f;
    if (fc > 3000.0f) fc = 3000.0f;

    st->sample_rate = sample_rate;
    st->delay = delay;
    st->g = g;
    st->fc = fc;
    st->pos = 0;
    st->lp_l = 0.0f;
    st->lp_r = 0.0f;
    /* TODO: one-pole коефіцієнт: a = 1 - exp(-2*pi*fc/sr) */
    st->a = 0.0f;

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

    /* ЗАГОТОВКА: passthrough (g ігнорується). Дописати крос-канальне гасіння,
     * щоб tools/measure.py показав >= 10 дБ придушення просочування. */
    for (int i = 0; i < frames; i++) {
        float l = in[2 * i];
        float r = in[2 * i + 1];
        out[2 * i] = l;
        out[2 * i + 1] = r;
    }
}
