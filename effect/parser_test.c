/* Тест парсера конфігу: без зависань і без виходу за межі рядка.
 * Компілюється й запускається у `make -C effect check`. */
#include <stdio.h>
#include <string.h>

#include "transaur_conf.h"

static int fails;

static void expect(const char *line, int want_found, float g, float fc, int delay, const char *hrir) {
    transaur_conf_t c = {.g = -1, .fc = -1, .delay = -1, .hrir = "?"};
    int found = transaur_conf_parse(line, &c);
    int ok = (found == want_found);
    if (ok && want_found) {
        ok = (g < 0 || c.g == g) && (fc < 0 || c.fc == fc) && (delay < 0 || c.delay == delay) &&
             (!hrir || strcmp(c.hrir, hrir) == 0);
    }
    if (!ok) {
        printf("FAIL: %-42s found=%d g=%.3f fc=%.1f d=%d hrir=%s\n", line, found, c.g, c.fc,
               c.delay, c.hrir);
        fails++;
    }
}

int main(void) {
    /* звичайні випадки */
    expect("g=0.60 delay=12 fc=1200", 1, 0.6f, 1200.0f, 12, "?");
    expect("g=0.55\n", 1, 0.55f, -1, -1, "?");
    expect("hrir=90:0 g=0.4", 1, 0.4f, -1, -1, "90:0");
    expect("hrir=auto", 1, -1, -1, -1, "auto");
    expect("g=0.6 delay=12 fc=1200 hrir=180:30", 1, 0.6f, 1200.0f, 12, "180:30");

    /* крайні випадки: не мусять ні падати, ні зациклюватись */
    expect("", 0, -1, -1, -1, NULL);
    expect("\n", 0, -1, -1, -1, NULL);
    expect("   \t ", 0, -1, -1, -1, NULL);
    expect("xxxxx", 0, -1, -1, -1, NULL);
    expect("g=", 1, 0.0f, -1, -1, NULL);
    expect("hrir=", 1, -1, -1, -1, "");
    expect("g=0.3g=0.4", 1, -1, -1, -1, NULL);   /* сміття після токена — не падаємо */
    expect("hrir=12345678901234567890", 1, -1, -1, -1, "123456789012345"); /* обрізано, без overflow */

    /* довгий токен без пробілів */
    char big[512];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    expect(big, 0, -1, -1, -1, NULL);

    if (fails) {
        printf("PASS? ні: %d провалів\n", fails);
        return 1;
    }
    printf("parser: 13/13 ok\n");
    return 0;
}
