/* SPDX-License-Identifier: GPL-3.0-only */
/* One held piano note from Erik37's engine and bank (genkigenki/erik37, MPL-2.0; the bank: the Salamander Grand Piano
 * V3, CC BY 3.0), as a WAV for tools/gen_tapes.py: mono, 44.1 kHz, 16 bit, the CONCERT tone, no room, no string
 * resonance, no release noise. tools/get_piano.sh builds it against Erik37's app/dsp/erk.c and runs it.
 *   erk_render BANK KEY VEL SECONDS OUT.wav        (KEY: MIDI, as it sounds) */
#include <stdio.h>
#include <stdlib.h>
#include "erk.h"

static uint8_t img[1 << 20];

int main(int argc, char **argv)
{
    static const erk_cfg CFG = {ERK_REV_OFF, 0, 0, 16000, 0, ERK_SAMPLED, 0};
    erk_bank bank;
    int32_t buf[2 * ERK_BLOCK];
    uint32_t n = 0, v;
    uint16_t a[2] = {1, 1}, c[2] = {2, 16};
    uint32_t b[2] = {44100, 88200};
    FILE *f;
    int nb, i, k;
    if (argc != 6) {
        fprintf(stderr, "usage: erk_render BANK KEY VEL SECONDS OUT.wav\n");
        return 2;
    }
    if (!(f = fopen(argv[1], "rb"))) { perror(argv[1]); return 1; }
    fread(img, 1, sizeof img, f);
    fclose(f);
    if (erk_bank_open(&bank, img)) { fprintf(stderr, "%s: not an Erik37 bank\n", argv[1]); return 1; }
    erk_init(&bank, &CFG);
    erk_set_tone(ERK_CONCERT, 50 * 32767 / 100, 16384);   /* (brilliance 50: neutral) */
    erk_set_room(ERK_REV_OFF, 0, 0);
    erk_set_resonance(0);
    erk_set_rel_level(0);
    erk_set_width(0);
    if (!(f = fopen(argv[5], "wb"))) { perror(argv[5]); return 1; }
    fseek(f, 44, SEEK_SET);
    erk_note_on(atoi(argv[2]), atoi(argv[3]));
    nb = (int)(atof(argv[4]) * 44100 / ERK_BLOCK);
    for (k = 0; k < nb; k++) {
        erk_render(buf, ERK_BLOCK);
        for (i = 0; i < ERK_BLOCK; i++) {
            int16_t s = (int16_t)(((buf[2 * i] + buf[2 * i + 1]) >> 1) >> 8);
            fwrite(&s, 2, 1, f);
        }
        n += ERK_BLOCK * 2u;
    }
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f); v = 36 + n; fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    fwrite(a, 2, 2, f); fwrite(b, 4, 2, f); fwrite(c, 2, 2, f);
    fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f);
    fclose(f);
    return 0;
}
