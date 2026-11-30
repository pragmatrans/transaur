/* Офлайн-обробник: build/transaur_offline <in.f32> <out.f32> <g> <delay> <fc> [hrir]
 * hrir: "ms:spreadr" (типово, рішення власника), "off", "auto" або "<азимут>:<висота>", напр. "90:0".
 * Формат: raw interleaved float32 stereo. */
#include "transaur.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: %s in.f32 out.f32 g delay fc [hrir=ms:spreadr|off|auto|ms:az|az:el]\n", argv[0]);
        return 2;
    }
    const char *inp = argv[1], *outp = argv[2];
    float g = (float)atof(argv[3]);
    int delay = atoi(argv[4]);
    float fc = (float)atof(argv[5]);
    const char *hrir = (argc > 6) ? argv[6] : "ms:spreadr";

    FILE *fi = fopen(inp, "rb");
    if (!fi) { perror("open in"); return 1; }
    FILE *fo = fopen(outp, "wb");
    if (!fo) { perror("open out"); fclose(fi); return 1; }

    transaur_t st;
    if (transaur_init(&st, 48000, delay, g, fc) != 0) {
        fprintf(stderr, "init failed\n");
        return 1;
    }
    if (transaur_set_hrir(&st, hrir) != 0) {
        fprintf(stderr, "bad hrir spec: %s\n", hrir);
        transaur_free(&st);
        return 2;
    }

    enum { FRAMES = 1024 } ;
    float in[FRAMES * 2], out[FRAMES * 2];
    size_t n;
    while ((n = fread(in, sizeof(float) * 2, FRAMES, fi)) > 0) {
        transaur_process(&st, in, out, (int)n);
        fwrite(out, sizeof(float) * 2, n, fo);
    }

    transaur_free(&st);
    fclose(fi);
    fclose(fo);
    return 0;
}
