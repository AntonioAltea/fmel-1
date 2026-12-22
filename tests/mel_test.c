/* SPDX-License-Identifier: GPL-3.0-only */
/* MEL's own checks on the host (tests/run_tests.sh):
 *   - the tapes: every zone decoded from its start meets each of its checkpoints (the encoder's state, MEL_CKS) to
 *     the bit, and its loop comes back to its start's state: the firmware's decoders are tools/gen_tapes.py's
 *     encoders' inverse (block ADPCM 4 and 6 bit, IMA);
 *   - the settings: what older versions saved loads as it was meant (13..15: six sounds, the SAX's place out);
 *   - the presets: saved, loaded back as they were (SETUP, ARP, SEQ left alone), there after a power-on; empty and
 *     foreign slots do nothing;
 *   - the vibraphone: a key played again under the pedal strikes as loud as the first;
 *   - the sequencer: a tie holds its note on (struck once), recorded step by step (keys held + SEL) and while playing
 *     (a key held on), and SEL held while playing with REC erases the steps it passes;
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
#if MEL_XLEN
    mel_x_check();                              /* (the violins: MEL_XDATA, its head and CRC) */
    CHECK(mel_x_ok, "the tapes in the free flash (MEL_XDATA) failed their check");
#endif
    for (zi = 0; zi < MEL_NZONES; zi++) {
        const mel_zone_t *z = &MEL_ZONE[zi];
        head_t h;
        uint32_t pos, ck0 = MEL_CKS[z->ck], bad = 0;
        if (z->kind == 1u || z->kind == 2u)
            continue;                           /* (SLOOP's engine, 8-bit PCM: none in the tapes now) */
        memset(&h, 0, sizeof h);
        h.z = z;
        h.d = zone_data(z);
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
    /* 16: five sounds, before the VIOLINS (as 12): they load, the VIOLINS' PLAY its own */
    settings_case(16, sizeof(mel_set12_t), 3, 5, 3, 5, 0);
    CHECK(set.play[5][0] == MEL_SET_PLAY[5][0] && set.play[5][3] == MEL_SET_PLAY[5][3],
          "settings 16: the VIOLINS' PLAY %d %d, not its own", set.play[5][0], set.play[5][3]);
    /* 17: as saved (F VIOLINS, a VIOLINS layer) */
    settings_case(17, sizeof(mel_set_t), 5, 6, 5, 6, 0);
    CHECK(set.ver == SET_VER, "settings: version %u", set.ver);
    printf("settings: 15, 14, 13, 12, 16, 17 load as meant\n");
}

static void presets_check(void)
{
    uint32_t k;
    int16_t was[NPREP];
    static const uint8_t junk[sizeof(mel_pre_t)] = {1, 2, 3};
    app_init();
    for (k = 0; k < NPREP; k++)                 /* a sound with nothing at its default */
        was[k] = set.p[k] = (int16_t)(PINFO[k][2] == PINFO[k][1] ? PINFO[k][0] : PINFO[k][1]);
    set.half = 1; by_lofi = 1; by_fx = 0;
    pre_save(2);
    CHECK(pre_is(&pre[2]) && pre_dirty == 4u, "presets: slot 3 is not the sound just saved");
    blob_save(2, &pre[2], sizeof pre[2]);
    blob_save(4, junk, sizeof junk);            /* (another firmware's) */
    for (k = 0; k < NPREP; k++) set.p[k] = PINFO[k][2];
    set.half = 0; by_lofi = 0; by_fx = 1;
    set.p[P_BPM] = 133; set.p[P_COLOR] = 3;
    memset(pre, 0, sizeof pre);
    pre_dirty = 0;
    app_init();                                 /* a power-on */
    set.p[P_BPM] = 133; set.p[P_COLOR] = 3;
    CHECK(pre[2].tag && !pre[4].tag && !pre[0].tag, "presets: after a power-on, slots 3, 5, 1: %u %u %u", pre[2].tag, pre[4].tag, pre[0].tag);
    pre_load(4);
    CHECK(set.p[P_BPM] == 133 && !set.half, "presets: an empty slot changed the sound");
    pre_load(2);
    for (k = 0; k < NPREP; k++)
        CHECK(set.p[k] == was[k], "presets: parameter %u loaded as %d, saved as %d", k, set.p[k], was[k]);
    CHECK(set.half == 1 && by_lofi == 1 && by_fx == 0, "presets: HALF SPEED, LOFI / FX out not as saved");
    CHECK(set.play[set.p[P_SOUND]][0] == was[P_TONE], "presets: the sound's own PLAY is not the preset's");
    CHECK(set.p[P_BPM] == 133 && set.p[P_COLOR] == 3, "presets: SETUP or the tempo changed");
    pre[2].p[P_SOUND] = 99;                     /* (out of range: its default) */
    blob_save(2, &pre[2], sizeof pre[2]);
    app_init();
    CHECK(pre[2].p[P_SOUND] == PINFO[P_SOUND][2], "presets: a sound out of range loaded");
    set.half = by_lofi = by_fx = 0;
    printf("presets: saved, back after a power-on as they were\n");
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
#if MEL_XLEN
    CHECK(mel_x_ok, "the tapes in the free flash (MEL_XDATA) failed their check");
#endif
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

static void seq_run_to(uint32_t step, uint32_t tick, uint32_t *strikes, uint32_t note)   /* the clock, a ms a go */
{
    uint32_t guard = 0;
    while ((seq_step != step || seq_tick != tick) && guard++ < 60000u) {
        uint32_t was = src[note] & S_SEQ;
        fm1_ms++;
        clock_run();
        if (strikes && !was && src[note] & S_SEQ) (*strikes)++;
    }
}
static void seq_check(void)
{
    uint32_t k, strikes = 0;
    app_init();
    for (k = 0; k < NP; k++)
        set.p[k] = PINFO[k][2];
    set.p[P_SLEN] = 8;
    set.p[P_SGATE] = 50;
    memset(set.steps, 0, sizeof set.steps);
    page = PG_SEQ;
    /* step recording: C4 played, SEL twice while it is held, let go; then E4 alone */
    seq_rec = 1; seq_cur = 0; chord_open = 0;
    in_set(60, S_KEY, 0); rec_note(60);
    rec_tie_step(); rec_tie_step();
    in_set(60, 0, S_KEY); rec_all_up();
    in_set(64, S_KEY, 0); rec_note(64); in_set(64, 0, S_KEY); rec_all_up();
    CHECK(set.steps[0][0] == 60 && set.steps[1][0] == (60 | TIE) && set.steps[2][0] == (60 | TIE) && set.steps[3][0] == 64
          && seq_cur == 4, "seq: step recording with ties: %d %d %d %d, cursor %u", set.steps[0][0], set.steps[1][0],
          set.steps[2][0], set.steps[3][0], seq_cur);
    /* played: C4 struck once over steps 0..2, held past their GATE, let go at step 2's (50%: its tick 12) */
    seq_rec = 0;
    clk_last = fm1_ms;
    seq_start(1);
    strikes = src[60] & S_SEQ ? 1u : 0u;
    seq_run_to(2, 8, &strikes, 60);
    CHECK(strikes == 1 && (src[60] & S_SEQ), "seq: a tied C4 struck %u times over 3 steps, %s in step 2", strikes,
          src[60] & S_SEQ ? "sounding" : "gone");
    seq_run_to(2, 16, &strikes, 60);
    CHECK(!(src[60] & S_SEQ), "seq: C4 still on past step 2's GATE");
    seq_run_to(3, 1, &strikes, 60);
    CHECK(strikes == 1 && (src[64] & S_SEQ), "seq: at step 3, C4 struck again or E4 not struck");
    /* REC while playing: G4 pressed in step 5, held into the middle of step 7: steps 6, 7 tied */
    seq_rec = 1;
    memset(rec_st, 255, sizeof rec_st);
    seq_run_to(5, 2, 0, 0);
    in_set(67, S_KEY, 0); rec_note(67);
    seq_run_to(7, 14, 0, 0);
    in_set(67, 0, S_KEY);
    seq_run_to(0, 14, 0, 0);
    CHECK(set.steps[5][0] == 67 && set.steps[6][0] == (67 | TIE) && set.steps[7][0] == (67 | TIE) && !set.steps[0][1],
          "seq: a key held while recording: %d %d %d", set.steps[5][0], set.steps[6][0], set.steps[7][0]);
    /* SEL held from step 1 into step 3: steps 1 .. 3 erased, 0 and 4 left */
    seq_run_to(1, 4, 0, 0);
    fm1_in.buttons |= 1u << BTN_SEL;
    step_erase(seq_step); seq_release();       /* (the press: buttons()'s) */
    seq_run_to(3, 6, 0, 0);
    fm1_in.buttons &= ~(1u << BTN_SEL);
    seq_run_to(5, 0, 0, 0);
    CHECK(set.steps[0][0] == 60 && !set.steps[1][0] && !set.steps[2][0] && !set.steps[3][0] && set.steps[5][0] == 67,
          "seq: SEL held erased %d %d %d %d %d", set.steps[0][0], set.steps[1][0], set.steps[2][0], set.steps[3][0],
          set.steps[5][0]);
    seq_start(0);
    seq_rec = 0;
    printf("seq: ties held on (step recorded and played in), SEL held erases\n");
}

int main(void)
{
    tapes_check();
    settings_check();
    presets_check();
    vibes_check();
    seq_check();
    output_check();
    printf(fails ? "MEL TESTS FAILED (%d)\n" : "mel tests passed\n", fails);
    return fails != 0;
}
