#ifndef HRIR_TABLE_H
#define HRIR_TABLE_H

/* Розміри таблиці HRIR (генерується tools/hrir_build.py). */
#define HRIR_TAPS 128
#define HRIR_NAZ  12   /* 0..330 крок 30°, за годинниковою, 0° = спереду */
#define HRIR_NEL  2    /* висоти 0° і 30° */

/* [азимут][висота][вухо 0=L,1=R][тап] */
extern const float hrir_table[HRIR_NAZ][HRIR_NEL][2][HRIR_TAPS];

#endif
