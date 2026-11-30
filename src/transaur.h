#ifndef TRANSAUR_H
#define TRANSAUR_H

#include <stddef.h>

#include "hrir_table.h"

/* Режим HRIR-шару (другий етап). */
enum {
    TRANSAUR_HRIR_OFF = 0,  /* без згортки (типово) */
    TRANSAUR_HRIR_ONE = 1,  /* один напрямок: transaur_set_hrir(st, "90:0") */
    TRANSAUR_HRIR_AUTO = 2, /* «широко»: сума напрямків -30° і +30° */
    TRANSAUR_HRIR_MS = 3    /* mid/side: M -> 0°, S -> бік ("ms", "ms:180") */
};

/* Стан ефекту. Буфери затримки виділяє transaur_init, звільняє transaur_free. */
typedef struct {
    int sample_rate;
    int delay;      /* семплів, 4..32 */
    float g;        /* 0.0 .. 0.6 */
    float fc;       /* Гц, 200..3000 */
    float *buf_l;   /* історія лівого каналу, size = delay */
    float *buf_r;
    int pos;
    float lp_l;     /* стан one-pole для лівого */
    float lp_r;
    float a;        /* коефіцієнт one-pole */

    /* HRIR-шар */
    int hrir_mode;  /* TRANSAUR_HRIR_* */
    int hrir_az;    /* індекс азимута в таблиці, 0..HRIR_NAZ-1 */
    int hrir_el;    /* індекс висоти, 0..HRIR_NEL-1 */
    int hrir_side_az; /* режим MS: індекс азимута S-каналу */
    int ms_pair;      /* режим MS: 1 = симетрична пара ±az замість одного HRIR */
    float *ms_hsl;    /* режим MS: змішаний IR S для лівого каналу */
    float *ms_hsr;    /* режим MS: змішаний IR S для правого каналу */
    int ms_spread;    /* режим MS: розкладання S на кілька джерел */
    int ms_refl;      /* режим MS: ранні відбиття з лінії затримки */
    float *ms_dl;     /* лінія затримки S (моно) */
    int ms_dlpos;
    float ms_lp;      /* ФНЧ для відбиттів */
    float lp_s;     /* режим MS: стан ФВЧ 100 Гц на S */
    float a_s;
    float ms_gain;  /* режим MS: нормування фронтального IR */
    float *hbuf;    /* історія входу для згортки, 2*HRIR_TAPS */
    int hpos;
} transaur_t;

int  transaur_init(transaur_t *st, int sample_rate, int delay, float g, float fc);
void transaur_reset(transaur_t *st);
void transaur_free(transaur_t *st);

/* Конфіг HRIR: "off", "auto", "ms", "ms:<азимут>" або "<азимут>:<висота>",
 * напр. "90:0", "180:30". "ms" = mid/side (side 90°), "ms:180" — агресивніше,
 * "ms:0" — вироджений випадок, тотожний "off".
 * Азимут за годинниковою стрілкою від «спереду» (90 = праворуч), 0..359;
 * висота 0..90 (таблиця має 0° і 30°, решта притягується до найближчої).
 * Повертає 0 успіх, -1 — невідомий рядок. */
int  transaur_set_hrir(transaur_t *st, const char *spec);

/* in/out: interleaved stereo float32, frames кадрів. Може бути in == out. */
void transaur_process(transaur_t *st, const float *in, float *out, int frames);

#endif

