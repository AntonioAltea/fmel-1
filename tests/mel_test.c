/* SPDX-License-Identifier: GPL-3.0-only */
/* MEL's own checks on the host (tests/run_tests.sh):
 *   - the tapes: every zone decoded from its start meets each of its checkpoints (the encoder's state, MEL_CKS) to
 *     the bit, and its loop comes back to its start's state: the firmware's decoders are tools/gen_tapes.py's
 *     encoders' inverse (block ADPCM 4 and 6 bit, IMA);
 *   - the settings: what older versions saved loads as it was meant (13..15: six sounds, the SAX's place out);
 *   - the vibraphone: a key played again under the pedal strikes as loud as the first;
 *   - the output: everything at full tilt (chords, DRIVE, ECHO, REVERB, the MASTER up) never wraps past full scale.
 * Built with the app itself (mel.c + tests/host.c), its main renamed. */
#include <math.h>
#define main host_main
#include "../firmware/src/mel.c"
#undef main

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void tapes_check(void)
{
    uint32_t zi, n = 0;
    for (zi = 0; zi < MEL_NZONES; zi++) {
        const mel_zone_t *z = &MEL_ZONE[zi];
        head_t h;
        uint32_t pos, ck0 = MEL_CKS[z->ck], bad = 0;
        if (z->kind == 1u || z->kind == 2u)
            continue;                           /* (SLOOP's engine, 8-bit PCM: none in the tapes now) */
        memset(&h, 0, sizeof h);
        h.z = z;
        h.pos = 0;
        h.pred = (int16_t)(ck0 & 0xFFFFu);
        h.idx = z->kind == 3u ? (int32_t)(ck0 >> 16) : (int16_t)(ck0 >> 16);
        for (pos = 0; pos < z->n; pos++) {
            if (pos % MEL_CK == 0u) {
                uint32_t ck = MEL_CKS[z->ck + pos / MEL_CK];
                int32_t p = (int16_t)(ck & 0xFFFFu), i = z->kind == 3u ? (int32_t)(ck >> 16) : (int16_t)(ck >> 16);
                if (h.pred != p || h.idx != i) bad++;
            }
            (void)adpcm_next(&h);
        }
        CHECK(!bad, "zone %u (kind %u, root %u): %u checkpoints off the decoder", zi, z->kind, z->root, bad);
        {                                       /* the loop: back at ls with the state there */
            uint32_t ck = MEL_CKS[z->ck + z->ls / MEL_CK];
            CHECK(h.pos == z->ls && h.pred == (int16_t)(ck & 0xFFFFu), "zone %u: the loop does not come back to its start", zi);
        }
        n++;
    }
    printf("tapes: %u zones decode onto their checkpoints\n", n);
}

/* a record as version `ver` saved it: the defaults, then the sound and the layer as given */
static void old_record(void *r, uint32_t ver, int sound, int layer, uint32_t nplay, int16_t mark)
{
    mel_set15_t *s = (mel_set15_t *)r;          /* (13 .. 15, and 11 / 12 / 16: the same start) */
    uint32_t k;
    memset(s, 0, sizeof *s);
    s->ver = (uint8_t)ver;
    s->np = NP;
    for (k = 0; k < NP; k++) s->p[k] = PINFO[k][2];
    s->p[P_SOUND] = (int16_t)sound;
    s->p[P_BSND] = (int16_t)layer;
    for (k = 0; k < nplay; k++)                 /* every sound's PLAY: its TONE marked with its place */
        s->play[k][0] = (int16_t)(mark + (int16_t)k);
}
static void settings_case(uint32_t ver, uint32_t len, int sound, int layer, int want_sound, int want_layer, uint32_t nplay)
{
    static mel_set15_t r;
    old_record(&r, ver, sound, layer, nplay, 40);
    host_set[0] = 1; host_set[1] = (uint8_t)len; host_set[2] = (uint8_t)(len >> 8); host_set[3] = (uint8_t)(len >> 16);
    memcpy(host_set + 4, &r, len);
    app_init();
    CHECK(PV(P_SOUND) == want_sound && PV(P_BSND) == want_layer,
          "settings %u: sound %d layer %d -> %d %d (want %d %d)", ver, sound, layer, (int)PV(P_SOUND), (int)PV(P_BSND),
          want_sound, want_layer);
    if (nplay) {                                /* the piano's PLAY from where that version kept it */
        int32_t at = ver == 15u ? 5 : 4;
        CHECK(set.play[4][0] == 40 + at, "settings %u: the piano's PLAY from %d, got TONE %d", ver, (int)at, set.play[4][0]);
    }
}
static void settings_check(void)
{
    /* 15: A FLUTE B CHOIR C CELLO D VIBES E SAX F PIANO */
    settings_case(15, sizeof(mel_set15_t), 5, 6, 4, 5, NSETS15);   /* the piano and a piano layer: E, its layer */
    settings_case(15, sizeof(mel_set15_t), 4, 5, 0, 0, NSETS15);   /* the SAX: A, no layer */
    settings_case(15, sizeof(mel_set15_t), 2, 4, 2, 4, NSETS15);   /* CELLO with a VIBES layer: as they were */
    /* 13, 14: E PIANO F SAX */
    settings_case(14, sizeof(mel_set15_t), 4, 6, 4, 0, NSETS15);
    settings_case(13, sizeof(mel_set15_t), 5, 5, 0, 5, NSETS15);
    /* 11, 12: five sounds, E PIANO (the same size as 16: told apart by the version) */
    settings_case(12, sizeof(mel_set12_t), 4, 2, 4, 2, 0);
    /* 16: as saved */
    settings_case(16, sizeof(mel_set_t), 3, 5, 3, 5, 0);
    CHECK(set.ver == SET_VER, "settings: version %u", set.ver);
    printf("settings: 15, 14, 13, 12, 16 load as meant\n");
}

static void output_check(void)
{
    static int32_t blk[2u * HALF_FRAMES];
    uint32_t i, k, s, clip = 0, nblk = 0;
    int32_t hi = 0, full = 32767 << APP_OUT_SC;
    app_init();
    for (k = P_WOW; k <= P_SPK; k++)            /* LOFI, FX and the speaker EQ all the way up */
        set.p[k] = PINFO[k][1];
    set.p[P_ATK] = 0;
    set.p[P_VEL] = 0;
    apply();
    for (s = 0; s < MEL_NSETS; s++) {
        set.p[P_SOUND] = (int16_t)s; apply();
        for (k = 0; k < 8u; k++) note_on(48u + 5u * k);   /* a big chord over three octaves */
        for (k = 0; k < 600u; k++) {            /* ~1.4 s */
            memset(blk, 0, sizeof blk);
            app_audio(blk, HALF_FRAMES);
            for (i = 0; i < 2u * HALF_FRAMES; i++) {
                int32_t a = blk[i] < 0 ? -blk[i] : blk[i];
                if (a > hi) hi = a;
                if (a > full) clip++;
            }
            nblk++;
        }
        for (k = 0; k < 8u; k++) note_off(48u + 5u * k);
    }
    CHECK(!clip, "output: %u samples past full scale", clip);
    CHECK(hi > full / 8, "output: too quiet to mean anything (peak %d)", (int)hi);
    printf("output: %u blocks at full tilt, peak %.1f dBFS, none past full scale\n", nblk,
           20.0 * log10((double)hi / (double)full));
}

static int32_t peak_for(uint32_t nblk)         /* the output's peak over nblk blocks */
{
    static int32_t blk[2u * HALF_FRAMES];
    uint32_t i, k;
    int32_t hi = 0;
    for (k = 0; k < nblk; k++) {
        memset(blk, 0, sizeof blk);
        app_audio(blk, HALF_FRAMES);
        for (i = 0; i < 2u * HALF_FRAMES; i++)
            if ((blk[i] < 0 ? -blk[i] : blk[i]) > hi) hi = blk[i] < 0 ? -blk[i] : blk[i];
    }
    return hi;
}
static void vibes_check(void)                   /* the vibraphone under the pedal: a key played again strikes anew, as
                                                 * loud as the first (it went on where its tape had died away to, each
                                                 * note quieter: players' reports, 2026-11) */
{
    int32_t first, last = 0;
    uint32_t k;
    app_init();
    for (k = 0; k < NP; k++)                    /* (the defaults: not what settings_check left saved) */
        set.p[k] = PINFO[k][2];
    set.p[P_SOUND] = 3; apply();                /* D VIBES, no layer */
    pedal_set(1);
    for (k = 0; k < 5u; k++) {
        src_set(60, S_KEY, 0);
        last = peak_for(25);                    /* (~0.15 s: the strike) */
        src_set(60, S_PED, S_KEY);             /* (let go under the pedal: it holds) */
        (void)peak_for(150);                    /* (~0.9 s ringing under the pedal) */
        if (!k) first = last;
    }
    pedal_set(0);
    (void)peak_for(700);                        /* (~4 s: let it all die away) */
    CHECK(last * 10 >= first * 8, "vibes: the 5th strike under the pedal at %d%% of the first", (int)(last * 100 / first));
    printf("vibes: the 5th strike under the pedal at %d%% of the first\n", (int)(last * 100 / first));
}

int main(void)
{
    tapes_check();
    settings_check();
    vibes_check();
    output_check();
    printf(fails ? "MEL TESTS FAILED (%d)\n" : "mel tests passed\n", fails);
    return fails != 0;
}
