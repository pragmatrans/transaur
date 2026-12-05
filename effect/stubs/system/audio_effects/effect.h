/* Мінімальні копії ABI-заголовків AOSP (system/media/audio_effects/include).
 * Потрібні ЛИШЕ для локальної перевірки синтаксису (`make check`), у дереві
 * використовуються справжні заголовки. Значення взяті з публічного ABI. */
#ifndef STUB_EFFECT_H
#define STUB_EFFECT_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>

/* Кодування як у платформі: major — у старших 16 бітах (2.0 -> 0x00020000).
 * 05.12.2026: зі старим maj<<8 (0x0200) .so відкидається завантажувачем:
 * "Bad API version 0x000200 ... expected major 0x000002" -> ефект не реєструється. */
#define EFFECT_API_VERSION_MAJOR(v) (((v) >> 16) & 0xFFFF)
#define EFFECT_API_VERSION_MINOR(v) ((v) & 0xFFFF)
#define EFFECT_MAKE_API_VERSION(maj, min) ((((maj) & 0xFFFF) << 16) | ((min) & 0xFFFF))
#define EFFECT_API_VERSION EFFECT_MAKE_API_VERSION(2, 0)

typedef struct effect_uuid_s {
    uint32_t timeLow;
    uint16_t timeMid;
    uint16_t timeHiAndVersion;
    uint16_t clockSeq;
    uint8_t node[6];
} effect_uuid_t;

/* Платформа: вказівник-на-вказівник (framework віддає адресу поля itfe нашого контексту). */
typedef struct effect_interface_s **effect_handle_t;

typedef struct audio_buffer_s {
    size_t frameCount;
    union {
        void *raw;
        int16_t *s16;
        int32_t *s32;
        float *f32;
    };
} audio_buffer_t;

/* Реальний ABI платформи (system/audio_effect.h): status/psize/vsize + гнучкий data[].
   Раніше тут був вигаданий cmdSize/retSize/dataSize — через це код SET/GET_PARAM
   компілювався, але не збігався з тим, що реально приходить від AudioFlinger. */
typedef struct effect_param_s {
    int32_t  status;
    uint32_t psize;
    uint32_t vsize;
    char     data[];
} effect_param_t;

#ifndef FXP_SIZE
#define FXP_SIZE(p) ((p)->psize)
#endif

typedef struct effect_descriptor_s {
    effect_uuid_t type;
    effect_uuid_t uuid;
    uint32_t apiVersion;
    uint32_t flags;
    uint16_t cpuLoad;
    uint16_t memoryUsage;
    char name[64];        /* у платформі: name, потім implementor */
    char implementor[64];
} effect_descriptor_t;

/* команди ефекту (стабільні значення з effect.h) */
enum {
    EFFECT_CMD_INIT = 0,
    EFFECT_CMD_SET_CONFIG = 1,
    EFFECT_CMD_RESET = 2,
    EFFECT_CMD_ENABLE = 3,
    EFFECT_CMD_DISABLE = 4,
    EFFECT_CMD_SET_PARAM = 5,
    EFFECT_CMD_SET_PARAM_DEFERRED = 6,
    EFFECT_CMD_SET_PARAM_COMMIT = 7,
    EFFECT_CMD_GET_PARAM = 8,
    EFFECT_CMD_SET_DEVICE = 9,
    EFFECT_CMD_SET_VOLUME = 10,
    EFFECT_CMD_SET_AUDIO_MODE = 11,
    EFFECT_CMD_SET_CONFIG_REVERSE = 12,
    EFFECT_CMD_SET_INPUT_DEVICE = 13,
    EFFECT_CMD_GET_CONFIG = 14,
    EFFECT_CMD_GET_CONFIG_REVERSE = 15,
};

#define EFFECT_FLAG_TYPE_INSERT 0x00000000
#define EFFECT_FLAG_INSERT_FIRST 0x00000000
#define EFFECT_FLAG_INSERT_LAST 0x00200000
#define EFFECT_FLAG_VOLUME_CTRL 0x00000020
#define EFFECT_FLAG_DEVICE_IND 0x00000800
#define EFFECT_FLAG_AUDIO_MODE_IND 0x00001000

#define EFFECT_CMD_MASK 0x000000FF

/* конфігурація ефекту (стабільна частина ABI) */
typedef struct audio_config_s {
    uint32_t sample_rate;
    uint32_t channel_mask;
    uint32_t format;
} audio_config_t;

#define EPSIZE sizeof(effect_param_t)
#define EPPORT_NOT_FOUND (-5)


static inline void fxp_set_status(void *fxp, int32_t status) {
    uint8_t *p = (uint8_t *)fxp;
    p[0] = (uint8_t)(status & 0xFF);
    p[1] = (uint8_t)((status >> 8) & 0xFF);
}

#endif /* STUB_EFFECT_H */
