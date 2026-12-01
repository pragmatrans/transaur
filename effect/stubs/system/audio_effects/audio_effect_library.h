/* Мінімальна копія ABI audio_effect_library (system/media/audio_effects/include).
 * Лише для локальної перевірки синтаксису. */
#ifndef STUB_AUDIO_EFFECT_LIBRARY_H
#define STUB_AUDIO_EFFECT_LIBRARY_H

#include "effect.h"

#define AUDIO_EFFECT_LIBRARY_TAG ((('A') << 24) | (('E') << 16) | (('L') << 8) | 'B')
#define EFFECT_LIBRARY_API_VERSION EFFECT_MAKE_API_VERSION(3, 0)
#define AUDIO_EFFECT_LIBRARY_INFO_SYM AE_LIBRARY_ENTRY
#define AUDIO_EFFECT_LIBRARY_INFO_SYM_AS_STR "AE_LIBRARY_ENTRY"

struct effect_interface_s {
    int32_t (*process)(effect_handle_t self, audio_buffer_t *in, audio_buffer_t *out);
    int32_t (*command)(effect_handle_t self, uint32_t cmdCode, uint32_t cmdSize, void *pCmdData,
                       uint32_t *replySize, void *pReplyData);
    int32_t (*get_descriptor)(effect_handle_t self, effect_descriptor_t *pDescriptor);
    int32_t (*process_reverse)(effect_handle_t self, audio_buffer_t *in, audio_buffer_t *out);
};

typedef struct audio_effect_library_s {
    uint32_t tag;
    uint32_t version;
    const char *name;
    const char *implementor;
    /* Платформа (Android 17): без deviceId. */
    int32_t (*create_effect)(const effect_uuid_t *uuid, int32_t sessionId, int32_t ioId,
                             effect_handle_t *pHandle);
    int32_t (*release_effect)(effect_handle_t handle);
    int32_t (*get_descriptor)(const effect_uuid_t *uuid, effect_descriptor_t *pDescriptor);
} audio_effect_library_t;

#endif
