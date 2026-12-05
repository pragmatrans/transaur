/* libtransaur — системний ефект (legacy software-effect ABI) для transaural-
 * крос-канального гасіння на двох стереопарах.
 *
 * Ядро DSP живе в ../src/transaur.c (його пише брат-VPS у репо transaur).
 * Тут — лише обгортка: життєвий цикл, параметри, читання файлу конфігурації.
 *
 * Керування без hidden API: застосунок не може писати кастомні параметри
 * ефекту, тому конфіг читається з файлу:
 *     /data/vendor/transaur.conf   ->   "g=0.60 delay=12 fc=1200"
 * Файл перечитується не частіше ніж раз на секунду.
 */
#define LOG_TAG "transaur"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>

// Заголовки legacy-API ефектів переїхали: у старих деревах це
// <system/audio_effects/{audio_effect_library,effect,effect_uuid}.h>, у нових (Android 17,
// Baklava) — <hardware/audio_effect.h> + <system/audio_effect.h>. Обидва варіанти лишаємо,
// щоб і локальна збірка (stub-и), і AOSP-дерево збирались з одного джерела.
#if defined(__has_include)
#  if __has_include(<hardware/audio_effect.h>)
#    include <hardware/audio_effect.h>
#    include <system/audio_effect.h>
#    define TRANSAUR_NEW_EFFECT_HEADERS 1
#  endif
#endif
#ifndef TRANSAUR_NEW_EFFECT_HEADERS
#include <system/audio_effects/audio_effect_library.h>
#include <system/audio_effects/effect.h>
#include <system/audio_effects/effect_uuid.h>
#endif

// У нових заголовках цих макросів немає — значення з AOSP (не змінювались з Android 4).
#ifndef EFFECT_FLAG_TYPE_INSERT
#define EFFECT_FLAG_TYPE_INSERT   0x00000000
#endif
#ifndef EFFECT_FLAG_INSERT_LAST
#define EFFECT_FLAG_INSERT_LAST   0x00100000
#endif
/* apiVersion ДЕСКРИПТОРА — своя константа, не з заголовків: у A17-дереві
   EFFECT_CONTROL_API_VERSION = 0x0200 (control-протокол, maj<<8), а дескриптор
   очікує major у старших 16 бітах. З 0x0200 EffectsFactory каже "Bad API version
   0x000200 ... expected major 0x000002" і НЕ реєструє ефект — перевірено на
   планшеті 05.12.2026 (libtransaur.so: apiVersion=0x00000200, flags=0x00100040). */
#define TRANSAUR_EFFECT_API_VERSION 0x00020000u
_Static_assert((TRANSAUR_EFFECT_API_VERSION >> 16) == 2,
               "major версії API мусить бути 2");

#include "transaur.h"
#include "transaur_conf.h"

/* Конфіг у /data/misc/audio (рідний каталог audioserver, тип audio_data_file).
   У /data/vendor тримати не можна: audioserver — core-домен, і neverallow у
   system/sepolicy/private/domain.te прямо забороняє йому читати /data/vendor за шляхом
   (Treble: core ↔ vendor спілкуються лише через відкриті fd/hwbinder). Перевірено збіркою 01.12. */
#define TRANSAUR_CONF      "/data/misc/audio/transaur.conf"
#define TRANSAUR_CONF_ETC  "/vendor/etc/transaur.conf"   /* дефолти, якщо користувач ще не писав */
/* Kill-switch для діагностики незавантажуваної збірки (lapis-ota/docs/BLACKBOX.md):
   "off"    — ефект відмовляється створюватись, HAL тихо його пропускає (перевірка «а чи не він?»);
   "nohrir" — працює без HRIR (перевірка «а чи не таблиця?»).
   Файла немає -> повний режим. Читається один раз на create, без property-залежностей. */
#define TRANSAUR_MODE      "/data/misc/audio/transaur.mode"

/* id параметра лежить на початку p->data. Раніше це був хелпер зі стабів — і його
   не було в реальних заголовках, тому збірка на білд-хості падала. Тепер — тут. */
/* Чи містить файл режиму саме цей рядок. Помилки читання = 0 (тобто «ні», працюємо як звично). */
static int mode_is(const char *want) {
    FILE *f = fopen(TRANSAUR_MODE, "re");
    if (!f) return 0;
    char buf[32] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    for (size_t i = 0; i < n; i++) if (buf[i] == '\n' || buf[i] == '\r') { buf[i] = 0; break; }
    return strncmp(buf, want, strlen(want)) == 0;
}

static uint32_t param_id(const char *data) {
    uint32_t id = 0;
    memcpy(&id, data, sizeof(id));
    return id;
}

/* Наші uuid. type — власний (не AOSP), щоб не конфліктувати зі стандартними. */
/* type == uuid: HAL-и цього дерева звіряють запитуваний UUID саме з полем type,
   тому окремий «тип» лише плутає пошук. */
/* type = стандартний SL_IID_VIRTUALIZER: вендорський HAL створює лише відомі йому
   типи ефектів; довільний тип він реєструє при старті, але відмовляється створювати. */
static const effect_uuid_t kType = {0xd3467faa, 0xacc7, 0x4d34, 0xacaf, {0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b}};
static const effect_uuid_t kImpl = {0x7a1f0c2f, 0x9b21, 0x4c33, 0x9a55, {0x1e, 0x2b, 0x3c, 0x4d, 0x5e, 0x6f}};

/* Ідентифікатори параметрів (f x p: status + id + дані) */
enum {
    PARAM_STRENGTH = 0, /* int16 0..1000 -> g = v/1000 */
    PARAM_DELAY = 1,    /* int16, семпли 4..32 */
    PARAM_FC = 2,       /* int16, Гц 200..3000 */
    PARAM_MODE = 3,     /* int16: 0=off, 1=ms:spreadr, 2=xtc, 3=ms:max */
};

typedef struct {
    /* Перше поле — і має бути першим: framework віддає нам назад адресу саме цього
       покажчика, тому (transaur_effect_t *)self працює без зсувів.
       Тип — не effect_handle_t: у платформі це вказівник-на-вказівник. */
    const struct effect_interface_s *itfe;
    transaur_t st;
    int enabled;
    uint32_t rate;
    uint32_t channels;
    float g;
    float fc;
    int delay;
    char hrir[16];   /* дефолт "ms:spreadr"; "off" | "auto" | "az:el" */
    time_t last_conf;
} transaur_effect_t;

static int32_t impl_process(effect_handle_t self, audio_buffer_t *in, audio_buffer_t *out);
static int32_t impl_command(effect_handle_t self, uint32_t cmdCode, uint32_t cmdSize, void *pCmdData,
                            uint32_t *replySize, void *pReplyData);
static int32_t impl_get_descriptor(effect_handle_t self, effect_descriptor_t *pDescriptor);

static const struct effect_interface_s kInterface = {
        .process = impl_process,
        .command = impl_command,
        .get_descriptor = impl_get_descriptor,
        .process_reverse = NULL,
};

static const effect_descriptor_t kDescriptor = {
        .type = kType,
        .uuid = kImpl,
        .apiVersion = TRANSAUR_EFFECT_API_VERSION,
        .flags = EFFECT_FLAG_TYPE_INSERT | EFFECT_FLAG_INSERT_LAST | EFFECT_FLAG_VOLUME_CTRL,
        .cpuLoad = 1,
        .memoryUsage = 64,
        .implementor = "Hermes transaur",
        .name = "Transaural Crosstalk Canceller",
};

static int clampf(float v, float lo, float hi) {
    return (int)(v < lo ? lo : (v > hi ? hi : v));
}

/* Перечитує файл конфігурації не частіше ніж раз на секунду. Битий файл — ігноруємо. */
static void refresh_conf(transaur_effect_t *e) {
    time_t now = time(NULL);
    if (now == e->last_conf) return;
    e->last_conf = now;

    FILE *f = fopen(TRANSAUR_CONF, "re");
    if (!f) f = fopen(TRANSAUR_CONF_ETC, "re");   /* ще не перезаписували — беремо дефолт із ROM */
    if (!f) return;
    transaur_conf_t c = {.g = e->g, .fc = e->fc, .delay = e->delay};
    strncpy(c.hrir, e->hrir, sizeof(c.hrir) - 1);
    char line[128];
    if (fgets(line, sizeof(line), f)) {
        transaur_conf_parse(line, &c);
    }
    fclose(f);

    float g = c.g, fc = c.fc;
    int delay = c.delay;
    char hrir[sizeof(c.hrir)];
    strncpy(hrir, c.hrir, sizeof(hrir));
    hrir[sizeof(hrir) - 1] = '\0';

    g = (float)clampf(g * 100.0f, 0.0f, 60.0f) / 100.0f;
    if (g < 0.0f) g = 0.0f;
    if (g > 0.6f) g = 0.6f;  /* межа SPEC: вище резонанс завеликий навіть із лімітером */
    if (fc < 200.0f) fc = 200.0f;
    if (fc > 3000.0f) fc = 3000.0f;
    if (delay < 4) delay = 4;
    if (delay > 32) delay = 32;

    int hrir_changed = (strcmp(hrir, e->hrir) != 0);
    if (g != e->g || fc != e->fc || delay != e->delay || hrir_changed) {
        transaur_free(&e->st);
        e->g = g;
        e->fc = fc;
        e->delay = delay;
        if (hrir_changed) {
            strncpy(e->hrir, hrir, sizeof(e->hrir) - 1);
            e->hrir[sizeof(e->hrir) - 1] = '\0';
        }
        transaur_init(&e->st, (int)e->rate, e->delay, e->g, e->fc);
        if (mode_is("nohrir")) strcpy(e->hrir, "off");
    if (transaur_set_hrir(&e->st, e->hrir) != 0) {
            /* невідомий напрямок — лишаємось без HRIR, але не ламаємось */
            strcpy(e->hrir, "off");
            transaur_set_hrir(&e->st, "off");
        }
    }
}

static int32_t impl_process(effect_handle_t self, audio_buffer_t *in, audio_buffer_t *out) {
    transaur_effect_t *e = (transaur_effect_t *)self;
    if (!e || !in || !out || !in->f32 || !out->f32) return -EINVAL;
    if (in->frameCount == 0) return 0;

    refresh_conf(e);

    if (!e->enabled || e->g <= 0.001f) {
        if (in->f32 != out->f32) memcpy(out->f32, in->f32, in->frameCount * 2 * sizeof(float));
        return 0;
    }
    transaur_process(&e->st, in->f32, out->f32, (int)in->frameCount);
    return 0;
}

static int32_t impl_command(effect_handle_t self, uint32_t cmdCode, uint32_t cmdSize, void *pCmdData,
                            uint32_t *replySize, void *pReplyData) {
    transaur_effect_t *e = (transaur_effect_t *)self;
    if (!e) return -EINVAL;

    switch (cmdCode) {
        case EFFECT_CMD_INIT:
            return 0;

        case EFFECT_CMD_SET_CONFIG: {
            if (!pCmdData || cmdSize < sizeof(effect_param_t) + sizeof(audio_config_t)) return -EINVAL;
            const audio_config_t *cfg = (const audio_config_t *)((const effect_param_t *)pCmdData)->data;
            uint32_t rate = cfg->sample_rate ? cfg->sample_rate : 48000;
            if (rate != e->rate) {
                transaur_free(&e->st);
                e->rate = rate;
                transaur_init(&e->st, (int)e->rate, e->delay, e->g, e->fc);
            }
            return 0;
        }

        case EFFECT_CMD_ENABLE:
            e->enabled = 1;
            return 0;

        case EFFECT_CMD_DISABLE:
            e->enabled = 0;
            return 0;

        case EFFECT_CMD_RESET:
            transaur_reset(&e->st);
            return 0;

        case EFFECT_CMD_SET_PARAM: {
            if (!pCmdData || cmdSize < sizeof(effect_param_t)) return -EINVAL;
            const effect_param_t *p = (const effect_param_t *)pCmdData;
            if (p->psize < sizeof(uint32_t)) return -EINVAL;
            if (sizeof(effect_param_t) + p->psize + p->vsize > cmdSize) return -EINVAL;
            uint32_t id = param_id(p->data);
            const int16_t *val = (const int16_t *)(p->data + p->psize);
            switch (id) {
                case PARAM_STRENGTH: e->g = (float)val[0] / 1000.0f; break;
                case PARAM_DELAY: e->delay = val[0] < 4 ? 4 : (val[0] > 32 ? 32 : val[0]); break;
                case PARAM_FC: e->fc = (float)val[0]; break;
                case PARAM_MODE: {
                    static const char *modes[] = {"off", "ms:spreadr", "xtc", "ms:max"};
                    int m = val[0];
                    if (m < 0 || m > 3) return -EINVAL;
                    snprintf(e->hrir, sizeof(e->hrir), "%s", modes[m]);
                    transaur_set_hrir(&e->st, e->hrir);
                    return 0;
                }
                default: return -EINVAL;
            }
            transaur_free(&e->st);
            transaur_init(&e->st, (int)e->rate, e->delay, e->g, e->fc);
            return 0;
        }

        case EFFECT_CMD_GET_PARAM: {
            if (!pCmdData || !replySize || !pReplyData) return -EINVAL;
            uint32_t id = param_id((const char *)pCmdData + sizeof(effect_param_t));
            effect_param_t *p = (effect_param_t *)pReplyData;
            int16_t value = 0;
            switch (id) {
                case PARAM_STRENGTH: value = (int16_t)(e->g * 1000.0f); break;
                case PARAM_DELAY: value = (int16_t)e->delay; break;
                case PARAM_FC: value = (int16_t)e->fc; break;
                case PARAM_MODE: value = 0; break;
                default: return -EINVAL;
            }
            /* Відповідь: status|psize|vsize|param|value — так, як читає AudioFlinger. */
            uint32_t need = sizeof(effect_param_t) + sizeof(uint32_t) + sizeof(int16_t);
            if (*replySize < need) return -ENOSPC;
            p->status = 0;
            p->psize = sizeof(uint32_t);
            p->vsize = sizeof(int16_t);
            memcpy(p->data, &id, sizeof(id));
            memcpy(p->data + p->psize, &value, sizeof(value));
            *replySize = need;
            return 0;
        }

        default:
            /* SET_DEVICE / SET_VOLUME / SET_AUDIO_MODE — приймаємо мовчки */
            return 0;
    }
}

static int32_t impl_get_descriptor(effect_handle_t self, effect_descriptor_t *pDescriptor) {
    if (!self || !pDescriptor) return -EINVAL;
    *pDescriptor = kDescriptor;
    return 0;
}

/* ---------- бібліотечний ABI ---------- */
/* Діагностика: HAL кличе ці функції — друкуємо, з яким UUID і що відповідаємо. */
#define TRANSAUR_TRACE(fmt, ...) ALOGI("[trace] " fmt, ##__VA_ARGS__)

static int32_t lib_create(const effect_uuid_t *uuid, int32_t sessionId, int32_t ioId,
                          effect_handle_t *pHandle) {
    (void)sessionId;
    (void)ioId;
    const uint32_t _tl = uuid ? *(const uint32_t *)uuid : 0u;
    TRANSAUR_TRACE("create_effect uuid=%08x impl=%d", _tl,
                   uuid && memcmp(uuid, &kImpl, sizeof(effect_uuid_t)) == 0);
    if (!uuid || !pHandle || memcmp(uuid, &kImpl, sizeof(effect_uuid_t)) != 0) {
        TRANSAUR_TRACE("create_effect -> EINVAL");
        return -EINVAL;
    }
    if (mode_is("off")) return -ENODEV;   /* діагностичний режим: HAL пропускає ефект */

    transaur_effect_t *e = (transaur_effect_t *)calloc(1, sizeof(*e));
    if (!e) return -ENOMEM;
    e->itfe = &kInterface;
    e->rate = 48000;
    e->channels = 2;
    e->g = 0.6f;
    e->fc = 1200.0f;
    e->delay = 12;
    strcpy(e->hrir, "ms:spreadr");  /* рішення власника 30.11.2026; конфіг може перекрити */
    if (transaur_init(&e->st, (int)e->rate, e->delay, e->g, e->fc) != 0) {
        free(e);
        return -ENOMEM;
    }
    if (mode_is("nohrir")) strcpy(e->hrir, "off");
    if (transaur_set_hrir(&e->st, e->hrir) != 0) {
        strcpy(e->hrir, "off");
        transaur_set_hrir(&e->st, "off");
    }
    *pHandle = (effect_handle_t)(void *)&e->itfe;
    return 0;
}

static int32_t lib_release(effect_handle_t handle) {
    transaur_effect_t *e = (transaur_effect_t *)handle;
    if (!e) return -EINVAL;
    transaur_free(&e->st);
    free(e);
    return 0;
}

static int32_t lib_get_descriptor(const effect_uuid_t *uuid, effect_descriptor_t *pDescriptor) {
    if (!uuid || !pDescriptor) return -EINVAL;
    const uint32_t _tl = *(const uint32_t *)uuid;
    const int _impl = memcmp(uuid, &kImpl, sizeof(effect_uuid_t)) == 0;
    const int _type = memcmp(uuid, &kType, sizeof(effect_uuid_t)) == 0;
    TRANSAUR_TRACE("get_descriptor uuid=%08x impl=%d type=%d", _tl, _impl, _type);
    if (!_impl && !_type) {
        TRANSAUR_TRACE("get_descriptor -> EINVAL");
        return -EINVAL;
    }
    *pDescriptor = kDescriptor;
    TRANSAUR_TRACE("get_descriptor -> OK");
    return 0;
}

__attribute__((visibility("default"))) const audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM = {
        .tag = AUDIO_EFFECT_LIBRARY_TAG,
        .version = EFFECT_LIBRARY_API_VERSION,
        .name = "Transaural Crosstalk Canceller",
        .implementor = "Hermes",
        .create_effect = lib_create,
        .release_effect = lib_release,
        .get_descriptor = lib_get_descriptor,
};
