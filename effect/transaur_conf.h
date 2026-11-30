#ifndef TRANSAUR_CONF_H
#define TRANSAUR_CONF_H

#include <stddef.h>

typedef struct {
    float g;
    float fc;
    int delay;
    char hrir[16];
} transaur_conf_t;

/* Розбирає один рядок конфігу виду "g=0.60 delay=12 fc=1200 hrir=auto".
 * Невідомі токени ігнорує. Ніколи не читає за межами рядка (обмежений strlen),
 * ніколи не зациклюється (прогрес гарантований на кожній ітерації).
 * Повертає 1, якщо розібрано хоч один відомий ключ, інакше 0. */
int transaur_conf_parse(const char *line, transaur_conf_t *out);

#endif
