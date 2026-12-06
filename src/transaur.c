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
 *
 * Етап 3 (MS.md): режим hrir=ms ділить мікс на mid (L+R)/2 і side (L-R)/2.
 * M рендериться фронтальним HRIR (0°), S — боковим (типово 90°, ms:180 —
 * агресивніше). Side нижче 100 Гц не рендериться (ФВЧ), інакше бубніння.
 * ms:0 за спекою тотожний off: нульовий side-напрямок нічого не додає,
 * тож режим вимикається.
 */
#define MS_DL 1536  /* 32 мс при 48 кГц — лінія затримки для ранніх відбиттів */
/* Геометрія власника (виміряно 06.12.2026, планшет на столі):
   вухо → свій динамік 48.5 см, вухо → чужий 54.4 см, різниця ходу 5.9 см.
   ITD крос-шляху = 5.9 см / 343 м/с = 173 мкс ≈ 8 семплів при 48 кГц.
   Азимут «чужого» динаміка від вуха ≈ 30°, елевація ≈ 27° вниз.
   Раніше стояло 29 семплів (604 мкс) — утричі більше за реальне, тому
   замість скасування виходила гребінка: «моно в центрі», без винесення. */
#define XTC_DL 128     /* лінія затримки XTC, семплів */
#define XTC_DELAY 8    /* 173 мкс при 48 кГц — з виміряної геометрії */
#define XTC_LP_A 0.145f /* тінь голови ~1.2 кГц при азимуті 30° */
#define XTC_MAX_K 0.89f /* 48.5/54.4 — відношення амплітуд прямого й крос-шляху */

#include "transaur.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Коефіцієнти high-shelf (RBJ), нормовані на a0. */
static void shelf_coef(float sr, float fc, float gain_db,
                       float *b0, float *b1, float *b2, float *a1, float *a2) {
    const float A = powf(10.0f, gain_db / 40.0f);
    const float w0 = 6.283185307179586f * fc / sr;
    const float cw = cosf(w0), sw = sinf(w0);
    const float alpha = sw * 0.5f * sqrtf(2.0f);
    const float sa = sqrtf(A);
    const float a0 = (A + 1) - (A - 1) * cw + 2 * sa * alpha;
    *b0 = A * ((A + 1) + (A - 1) * cw + 2 * sa * alpha) / a0;
    *b1 = -2 * A * ((A - 1) + (A + 1) * cw) / a0;
    *b2 = A * ((A + 1) + (A - 1) * cw - 2 * sa * alpha) / a0;
    *a1 = 2 * ((A - 1) - (A + 1) * cw) / a0;
    *a2 = ((A + 1) - (A - 1) * cw - 2 * sa * alpha) / a0;
}

/* Коефіцієнти peak-фільтра (RBJ), нормовані на a0. */
static void peak_coef(float sr, float fc, float gain_db, float q,
                      float *b0, float *b1, float *b2, float *a1, float *a2) {
    const float A = powf(10.0f, gain_db / 40.0f);
    const float w0 = 6.283185307179586f * fc / sr;
    const float cw = cosf(w0), sw = sinf(w0);
    const float alpha = sw / (2.0f * q);
    const float a0 = 1 + alpha / A;
    *b0 = (1 + alpha * A) / a0;
    *b1 = (-2 * cw) / a0;
    *b2 = (1 - alpha * A) / a0;
    *a1 = (-2 * cw) / a0;
    *a2 = (1 - alpha / A) / a0;
}



#define TRANSAUR_PI 3.14159265358979323846
#define TRANSAUR_MS_HP_HZ 100.0f              /* нижче цього side не рендеримо */

/* Вирівнювання АЧХ IR до 1 на всіх чистотах (фаза й ITD зберігаються).
   S-канал дифузний, його не можна фарбувати HRTF: у таблиці АЧХ гуляє
   -6..+5 дБ по смугах (на 90 градусах дальнє вухо взагалі -13 дБ), тому
   рівень режиму залежав від матеріалу. Плоска АЧХ = рівень 1:1 з off на
   будь-якому матеріалі, ширину дають фаза й міжвухові затримки.
   DC-бін прибираємо: IR не має нести сталу складову. */
static void ir_flatten(float *h) {
    double re[HRIR_TAPS], im[HRIR_TAPS], t[HRIR_TAPS];
    for (int k = 0; k < HRIR_TAPS; k++) {
        double sr = 0.0, si = 0.0;
        for (int n = 0; n < HRIR_TAPS; n++) {
            const double ph = 2.0 * TRANSAUR_PI * (double)k * (double)n / (double)HRIR_TAPS;
            sr += h[n] * cos(ph);
            si -= h[n] * sin(ph);
        }
        re[k] = sr; im[k] = si;
    }
    for (int k = 0; k < HRIR_TAPS; k++) {
        const double mag = sqrt(re[k] * re[k] + im[k] * im[k]);
        if (k == 0 || mag < 1e-6) { re[k] = im[k] = 0.0; continue; }
        re[k] /= mag; im[k] /= mag;
    }
    for (int n = 0; n < HRIR_TAPS; n++) {
        double v = 0.0;
        for (int k = 0; k < HRIR_TAPS; k++) {
            const double ph = 2.0 * TRANSAUR_PI * (double)k * (double)n / (double)HRIR_TAPS;
            v += re[k] * cos(ph) - im[k] * sin(ph);
        }
        t[n] = v / (double)HRIR_TAPS;
    }
    for (int n = 0; n < HRIR_TAPS; n++) h[n] = (float)t[n];
}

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
    st->lp_s = 0.0f;
    st->hrir_mode = TRANSAUR_HRIR_OFF;
    st->hrir_az = 0;
    st->hrir_el = 0;
    st->hrir_side_az = 3;  /* 90° */
    st->hpos = 0;
    /* one-pole: a = 1 - exp(-2*pi*fc/sr) */
    st->a = 1.0f - (float)exp(-2.0 * TRANSAUR_PI * (double)fc / (double)sample_rate);
    st->a_s = 1.0f - (float)exp(-2.0 * TRANSAUR_PI * (double)TRANSAUR_MS_HP_HZ / (double)sample_rate);
    st->ms_gain = 1.0f;
    st->ms_pair = 0;
    st->ms_spread = 0;
    st->ms_refl = 0;
    st->ms_dlpos = 0;
    st->ms_lp = 0.0f;
    st->ms_hf = 0;

    st->buf_l = (float *)calloc((size_t)delay, sizeof(float));
    st->buf_r = (float *)calloc((size_t)delay, sizeof(float));
    st->hbuf = (float *)calloc(2 * (size_t)HRIR_TAPS, sizeof(float));
    st->ms_dl = (float *)calloc((size_t)MS_DL, sizeof(float));
    st->xtc_dl = (float *)calloc(2 * (size_t)XTC_DL, sizeof(float));
    if (!st->buf_l || !st->buf_r || !st->hbuf || !st->ms_dl) {
        free(st->buf_l);
        free(st->buf_r);
        free(st->hbuf);
        free(st->ms_dl);
        free(st->xtc_dl);
        st->buf_l = st->buf_r = st->hbuf = st->ms_dl = NULL;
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
    st->lp_s = 0.0f;
}

void transaur_free(transaur_t *st) {
    if (!st) return;
    free(st->buf_l);
    free(st->buf_r);
    free(st->hbuf);
    free(st->ms_dl);
    st->buf_l = st->buf_r = st->hbuf = st->ms_dl = NULL;
}

int transaur_set_hrir(transaur_t *st, const char *spec) {
    if (!st || !spec) return -1;
    /* "xtc" або "<режим>:xtc" — після рендера додаємо крос-канальну компенсацію.
       Голий "xtc" == ms:spreadr + XTC (віртуалайзер для колонок). */
    int xtc = 0;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", spec);
    char *q = strstr(buf, "xtc");
    if (q) {
        xtc = 1;
        if (q == buf) {
            snprintf(buf, sizeof(buf), "ms:spreadr");
        } else {
            char *cut = (q > buf && q[-1] == ':') ? q - 1 : q;
            *cut = 0;
        }
    }
    spec = buf;
    st->xtc_on = xtc;
    st->xtc_pos = 0;
    st->xtc_lp[0] = st->xtc_lp[1] = 0.0f;
    if (xtc && st->xtc_dl) memset(st->xtc_dl, 0, 2 * (size_t)XTC_DL * sizeof(float));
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
    if (strncmp(spec, "ms", 2) == 0 && (spec[2] == 0 || spec[2] == ':')) {
        long az = 90;  /* типовий side-напрямок */
        int pair = 0, rear = 0, spread = 0;
        const char *p = spec + 2;
        if (*p == ':') {
            p++;
            if (strncmp(p, "max", 3) == 0) { pair = 1; spread = 2; rear = 1; p += 3; }
            else if (strncmp(p, "spreadr", 7) == 0) { pair = 1; spread = 1; rear = 1; p += 7; }
            else if (strncmp(p, "spread", 6) == 0) { pair = 1; spread = 1; p += 6; }
            else if (strncmp(p, "pairr", 5) == 0) { pair = 1; rear = 1; p += 5; }
            else if (strncmp(p, "pair", 4) == 0) { pair = 1; p += 4; }
            if (*p == ':') p++;
            if (*p) {
                char *end = NULL;
                az = strtol(p, &end, 10);
                if (!end || end == p || *end != '\0') return -1;
            }
        }
        if (az < -359 || az > 359) return -1;
        az = ((az % 360) + 360) % 360;
        if (az == 0 && !pair) {  /* ms:0 — вироджений, тотожний off */
            st->hrir_mode = TRANSAUR_HRIR_OFF;
            return 0;
        }
        st->hrir_side_az = (int)(((az + 15) / 30) % HRIR_NAZ);
        st->ms_pair = pair;
        st->ms_spread = spread;
        st->ms_refl = rear;
        st->ms_ap = pair;           /* 1-порядкові allpass різного знака в L/R */
        st->ms_drym = pair;         /* M не женемо через HRIR: піна-нотч зникає */
        st->ap_a[0] = 0.45f;
        st->ap_a[1] = -0.45f;
        st->ap_x1[0] = st->ap_x1[1] = 0.0f;
        st->ap_y1[0] = st->ap_y1[1] = 0.0f;
        if (pair) {
            /* Знакова форма: лівий канал S йде через IR лівого боку (−az),
               правий — через IR правого боку (+az) з протилежним знаком.
               Дає сильну протифазу (ширина) і нульовий перекіс рівнів.
               spread додає ще два джерела ззаду-збоку (az+30, az+60). */
            static const int off3[3] = { 0, 30, 60 };
            static const float wgt3[3] = { 1.0f, 0.70f, 0.45f };
            static const int off4[4] = { 0, 30, 60, 90 };
            static const float wgt4[4] = { 1.0f, 0.80f, 0.65f, 0.45f };
            const int *off = (spread == 2) ? off4 : off3;
            const float *wgt = (spread == 2) ? wgt4 : wgt3;
            const int nk = (spread == 2) ? 4 : (spread ? 3 : 1);
            const float k = 1.0f;
            for (int t = 0; t < HRIR_TAPS; t++) {
                st->ms_hsl[t] = 0.0f;
                st->ms_hsr[t] = 0.0f;
            }
            for (int n = 0; n < nk; n++) {
                const long aL = (long)az + off[n];
                const int iL = (int)(((360 - (aL % 360) + 15) / 30) % HRIR_NAZ);
                const int iR = (int)(((aL + 15) / 30) % HRIR_NAZ);
                for (int t = 0; t < HRIR_TAPS; t++) {
                    st->ms_hsl[t] += k * wgt[n] * hrir_table[iL][0][0][t];
                    st->ms_hsr[t] -= k * wgt[n] * hrir_table[iR][0][1][t];
                }
            }
            if (spread == 2) {
                /* спреди підрізають верх (далекі азимути глухіші) — повертаємо
                   смугою вище 5.5 кГц, щоб «об'єм» не коштував тембру */
                /* бокові HRIR мають власний піна-провал на 7.5 кГц (це чутно
                   як «ріже частоту») — вирівнюємо на виході, а не в IR */
                /* широкий, низькодобротний підйом: вузький пік Q3.5 дзвенить
                   («свистить»), а рівно підняти 7–8 кГц достатньо */
                /* M іде сухим (піна-нотч більше не чіпає центр), тому EQ не
                   потрібен: будь-який підйом 6–8 кГц тепер чути як «цикає» */
                peak_coef(48000.0f, 7500.0f, 0.0f, 1.0f,
                          &st->eq_b0, &st->eq_b1, &st->eq_b2, &st->eq_a1, &st->eq_a2);
                shelf_coef(48000.0f, 10000.0f, 0.0f,
                           &st->eq2_b0, &st->eq2_b1, &st->eq2_b2, &st->eq2_a1, &st->eq2_a2);
                st->ms_hf = 1;
            }
        }
        if (!pair) {
            for (int t = 0; t < HRIR_TAPS; t++) {
                st->ms_hsl[t] = hrir_table[st->hrir_side_az][0][0][t];
                st->ms_hsr[t] = hrir_table[st->hrir_side_az][0][1][t];
            }
        }
        /* АЧХ S-каналу -> 1 на кожне вухо: і змішаний IR (pair/spread/max), і
           одиничний. Енергетичне нормування не годилось - воно тримає лише
           сумарну енергію, а розкид АЧХ (+3.2 дБ на музиці, 3229 семплів у
           лімітері) саме звідти. Фаза/ITD лишаються, ширина не страждає. */
        ir_flatten(st->ms_hsl);
        ir_flatten(st->ms_hsr);
        /* нормування: енергія середнього фронтального IR -> 1 */
        float e = 0.0f;
        for (int t = 0; t < HRIR_TAPS; t++) {
            const float h = 0.5f * (hrir_table[0][0][0][t] + hrir_table[0][0][1][t]);
            e += h * h;
        }
        st->ms_gain = (e > 1e-9f) ? 1.0f / sqrtf(e) : 1.0f;
        st->hrir_mode = TRANSAUR_HRIR_MS;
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

/* Mid/side рендеринг одного кадру: M -> фронт (0°), S -> side_az (ФВЧ 100 Гц).
 * Історія згортки та сама (2 x HRIR_TAPS), але канали 0/1 = M/S, не L/R.
 * Фронт береться як середнє двох вух (hL+hR)/2: у самої пари D1 на 0° є ILD
 * -1.1 дБ і кореляція 0.80, тобто без усереднення центр їхав би вбік мовчки.
 * ms_gain нормує середній фронтальний IR до одиничної енергії в кожному вусі.
 */
static void hrir_ms_frame(transaur_t *st, float xl, float xr, float *ol, float *orr) {
    float *hist = st->hbuf;
    const int p = st->hpos;
    const float m = 0.5f * (xl + xr);
    const float s = 0.5f * (xl - xr);
    st->lp_s += st->a_s * (s - st->lp_s);
    const float shp = s - st->lp_s;  /* side без низу: інакше бубніння */

    hist[2 * p] = m;
    hist[2 * p + 1] = shp;

    const float *hfl = hrir_table[0][0][0], *hfr = hrir_table[0][0][1];
    const float *hsl = st->ms_hsl;
    const float *hsr = st->ms_hsr;
    float mm = 0.0f, sl = 0.0f, sr = 0.0f;
    int k = p;
    for (int t = 0; t < HRIR_TAPS; t++) {
        const float hm = hist[2 * k], hs = hist[2 * k + 1];
        mm += 0.5f * (hfl[t] + hfr[t]) * hm;
        sl += hsl[t] * hs;
        sr += hsr[t] * hs;
        if (--k < 0) k = HRIR_TAPS - 1;
    }

    if (st->ms_ap) {
        /* allpass-декорреляція: L і R отримують різний фазовий зсув S →
           ширина не падає, як від дзеркальних IR, і перекосу рівнів нема */
        const float e0[2] = { sl, sr };
        for (int ch = 0; ch < 2; ch++) {
            const float a = st->ap_a[ch];
            const float y = a * e0[ch] + st->ap_x1[ch] - a * st->ap_y1[ch];
            st->ap_x1[ch] = e0[ch];
            st->ap_y1[ch] = y;
            if (ch == 0) { sl = y; } else { sr = y; }
        }
    }

    if (st->ms_pair && st->ms_refl) {
        /* ранні відбиття: 13/19/27 мс, протифазно в L/R, трохи приглушені —
           дають «огорожу» навколо голови, не забираючи ширину */
        static const int dly[3] = { 624, 912, 1296 };
        static const float gn[3] = { 0.30f, 0.22f, 0.15f };
        st->ms_dl[st->ms_dlpos] = shp;
        float e = 0.0f;
        for (int i = 0; i < 3; i++) {
            int kk = st->ms_dlpos - dly[i];
            if (kk < 0) kk += MS_DL;
            e += gn[i] * st->ms_dl[kk];
        }
        st->ms_lp += 0.25f * (e - st->ms_lp);
        sl += st->ms_lp;
        sr -= st->ms_lp;
        if (++st->ms_dlpos == MS_DL) st->ms_dlpos = 0;
    }

    if (++st->hpos == HRIR_TAPS) st->hpos = 0;
    const float mv = st->ms_drym ? m : st->ms_gain * mm;
    *ol = mv + sl;
    *orr = mv + sr;
}

/* Бінауральна згортка одного кадру. xl/xr — вхід, ol/or — вихід (не лімітовані). */
static void hrir_frame(transaur_t *st, float xl, float xr, float *ol, float *orr) {
    if (st->hrir_mode == TRANSAUR_HRIR_MS) {
        hrir_ms_frame(st, xl, xr, ol, orr);
        return;
    }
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

        float yl = limit(xl - g * lp_l);
        float yr = limit(xr - g * lp_r);

        st->buf_l[pos] = yl;
        st->buf_r[pos] = yr;
        if (++pos == d) pos = 0;
        if (++ri == d) ri = 0;

        if (st->ms_hf) {
            const float e0[2] = { yl, yr };
            for (int ch = 0; ch < 2; ch++) {
                const float x0 = e0[ch];
                const float y0 = st->eq_b0 * x0 + st->eq_b1 * st->eq_x1[ch]
                               + st->eq_b2 * st->eq_x2[ch]
                               - st->eq_a1 * st->eq_y1[ch] - st->eq_a2 * st->eq_y2[ch];
                st->eq_x2[ch] = st->eq_x1[ch]; st->eq_x1[ch] = x0;
                st->eq_y2[ch] = st->eq_y1[ch]; st->eq_y1[ch] = y0;
                const float z0 = st->eq2_b0 * y0 + st->eq2_b1 * st->eq2_x1[ch]
                               + st->eq2_b2 * st->eq2_x2[ch]
                               - st->eq2_a1 * st->eq2_y1[ch] - st->eq2_a2 * st->eq2_y2[ch];
                st->eq2_x2[ch] = st->eq2_x1[ch]; st->eq2_x1[ch] = y0;
                st->eq2_y2[ch] = st->eq2_y1[ch]; st->eq2_y1[ch] = z0;
                if (ch == 0) { yl = z0; } else { yr = z0; }
            }
        }
        /* XTC: крос-канальна компенсація. Протилежний канал приходить із
           затримкою ITD (~0.6 мс) і з тінню голови (ФНЧ); віднімаємо його з
           протилежним знаком. Саме це й дає «за спиною» на колонках —
           без XTC будь-який HRIR/ширина лишається лише «ширше». */
        if (st->xtc_on && st->xtc_dl) {
            const int w = st->xtc_pos;
            st->xtc_dl[2 * w] = yl;
            st->xtc_dl[2 * w + 1] = yr;
            int r = w - XTC_DELAY;
            if (r < 0) r += XTC_DL;
            const float cross_l = st->xtc_dl[2 * r + 1];  /* правий → ліве вухо */
            const float cross_r = st->xtc_dl[2 * r];      /* лівий → праве вухо */
            st->xtc_lp[0] += XTC_LP_A * (cross_l - st->xtc_lp[0]);
            st->xtc_lp[1] += XTC_LP_A * (cross_r - st->xtc_lp[1]);
            const float k = st->g * XTC_MAX_K;
            const float comp = 1.0f / (1.0f - 0.25f * k);  /* м'якша компенсація: без кліпу */
            /* headroom 0.9: XTC піднімає піки, без запасу ловимо кліп */
            yl = limit(0.9f * (yl - k * st->xtc_lp[0]) * comp);
            yr = limit(0.9f * (yr - k * st->xtc_lp[1]) * comp);
            if (++st->xtc_pos == XTC_DL) st->xtc_pos = 0;
        }

        out[2 * i] = yl;
        out[2 * i + 1] = yr;
    }

    st->pos = pos;
    st->lp_l = lp_l;
    st->lp_r = lp_r;
}