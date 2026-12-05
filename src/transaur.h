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
    float ms_hsl[HRIR_TAPS]; /* режим MS: IR S для лівого каналу, АЧХ = 1 */
    float ms_hsr[HRIR_TAPS];
    int ms_spread;    /* режим MS: розкладання S на кілька джерел */
    int ms_refl;      /* режим MS: ранні відбиття з лінії затримки */
    float *ms_dl;     /* лінія затримки S (моно) */
    int ms_dlpos;
    float ms_lp;      /* ФНЧ для відбиттів */
    int xtc_on;       /* 1 = крос-канальна компенсація (віртуалайзер для колонок) */
    float *xtc_dl;    /* стерео лінія затримки XTC (2*XTC_DL) */
    int xtc_pos;
    float xtc_lp[2];  /* ФНЧ тіньової складової протилежного каналу */
    int ms_hf;        /* 1 = вирівнювання провалу ВЧ на виході */
    float eq_b0, eq_b1, eq_b2, eq_a1, eq_a2;  /* peak-EQ (норм. на a0) */
    float eq_x1[2], eq_x2[2], eq_y1[2], eq_y2[2];
    int ms_ap;              /* 1 = декорреляція S різними allpass у L/R */
    int ms_drym;            /* 1 = центр (M) БЕЗ HRIR: голос не ночується */
    float ap_a[2], ap_x1[2], ap_y1[2];
    float eq2_b0, eq2_b1, eq2_b2, eq2_a1, eq2_a2;  /* другий каскад: high-shelf */
    float eq2_x1[2], eq2_x2[2], eq2_y1[2], eq2_y2[2];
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

