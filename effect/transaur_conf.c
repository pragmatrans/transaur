#include "transaur_conf.h"

#include <stdlib.h>
#include <string.h>

static int is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0';
}

/* Копіює токен (до пробілу/кінця) у dst, повертає нову позицію. */
static const char *copy_token(const char *p, char *dst, size_t cap) {
    size_t k = 0;
    while (!is_space(*p)) {
        if (k + 1 < cap) dst[k++] = *p;
        p++;
    }
    dst[k] = '\0';
    return p;
}

int transaur_conf_parse(const char *line, transaur_conf_t *out) {
    if (!line || !out) return 0;
    int found = 0;
    const char *p = line;

    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\r' || *p == '\n') break;

        if (strncmp(p, "g=", 2) == 0) {
            out->g = strtof(p + 2, NULL);
            found = 1;
        } else if (strncmp(p, "fc=", 3) == 0) {
            out->fc = strtof(p + 3, NULL);
            found = 1;
        } else if (strncmp(p, "delay=", 6) == 0) {
            out->delay = atoi(p + 6);
            found = 1;
        } else if (strncmp(p, "hrir=", 5) == 0) {
            copy_token(p + 5, out->hrir, sizeof(out->hrir));
            found = 1;
        }

        /* гарантований прогрес: перескакуємо поточний токен */
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    }
    return found;
}
