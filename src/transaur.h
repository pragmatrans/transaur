#ifndef TRANSAUR_H
#define TRANSAUR_H

#include <stddef.h>

/* Стан ефекту. Буфери затримки виділяє transaur_init, звільняє transaur_free. */
typedef struct {
    int sample_rate;
    int delay;      /* семплів, 4..32 */
    float g;        /* 0.0 .. 1.0 */
    float fc;       /* Гц, 200..3000 */
    float *buf_l;   /* історія лівого каналу, size = delay */
    float *buf_r;
    int pos;
    float lp_l;     /* стан one-pole для лівого */
    float lp_r;
    float a;        /* коефіцієнт one-pole */
} transaur_t;

int  transaur_init(transaur_t *st, int sample_rate, int delay, float g, float fc);
void transaur_reset(transaur_t *st);
void transaur_free(transaur_t *st);

/* in/out: interleaved stereo float32, frames кадрів. Може бути in == out. */
void transaur_process(transaur_t *st, const float *in, float *out, int frames);

#endif
