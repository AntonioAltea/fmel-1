/* SPDX-License-Identifier: GPL-3.0-only */
/* MEL: a tape keyboard for the FM-1, after the Mellotron M400, with a love of old tape. Every key has its own tape:
 * press it and the tape runs past the head; let go and a spring pulls it back (pressed again before it is back, it
 * starts where it is; the piano and the vibraphone are struck anew). Built on Dinghy (its platform.c: updates, the USB rescue, USB-MIDI, USB audio, the panel,
 * the screen, settings).
 *
 * The panel: a button is a section; pressed again it turns its pages; SELECT is the hand on the reel. On every page the
 * four knobs do what the screen's aluminium plate says (on FX pages the last one is always MIX).
 *   HOME   PLAY    the M400: TONE, PITCH (semitones), ATTACK, RELEASE (each sound its own: SETUP's SOUNDS);
 *                  HOME again: the next sound
 *   SEL    LAYER   a second sound on the same tape's other track: SOUND (OFF A B C D E), MIX (between the two), OCTAVE,
 *                  DETUNE; on its page SEL again turns the SOUND (lit: a layer sounds)
 *   LFO    LOFI    TAPE (the motor): WOW, FLUTTER, DRIFT, DROPOUT  -  WEAR (the sound): DRIVE (into the tape:
 *                  saturation), AGE (a copy of a copy: the band narrows, and the copying deck adds its flutter,
 *                  drive), HISS, CRUSH
 *   FX     FX      VIBRATO: RATE DEPTH TONE MIX - ECHO: TIME REPEATS TONE MIX - REVERB: SIZE TYPE TONE MIX (KNOB 3
 *                  always TONE, KNOB 4 always MIX)
 *          held    LFO held 0.6 s: LOFI out / in; FX held: FX out / in (each on its own; the EQ stays; lit: in, dark: out)
 *   EDIT           free (for later: chords, scales)
 *   GLO    SETUP   LENGTH (a note: as long as held / 8 s, as on the M400), SCREEN (the old-tape look / clean),
 *                  COLOUR; the SMK-37: VELOCITY (how much how hard you play changes the level; 0: none)
 *          EQ      GLO again: SPEAKER: Felucca's SPEAKER EQ, FLAT, LOWCUT, BASS+, and HIGHCUT
 *          SOUNDS  GLO again: PLAY OWN (each sound its own PLAY) / SHARED (one for all); every sound's PLAY, a table
 *          MIDI    GLO again: CHANNEL, OMNI or 1..16: the one heard (the keys sent out on it; OMNI: 1); the 16
 *                  channels, those heard lit, where messages come marked
 *   ARP    ARP     on / off and its page: MODE, RATE, OCTAVES, GATE (the tempo shown)
 *   SEQ    SEQ     16 steps of up to 4 notes: STEP, LENGTH, SWING, GATE (the tempo shown); PLAY start / stop, REC record
 *                  (step recording: SEL is a rest, with keys held a tie; playing: a key held on ties, SEL held
 *                  erases); REC held 1 s clears the pattern
 *   PRESETS the sound: A FLUTE, B CHOIR, C CELLO, D VIBES, E PIANO, F VIOLINS (a track selector: it stops at A and F; HOME goes
 *          round)   ALGORITHM the tempo, anywhere
 *   ENV    HOLD    the notes stay after you let go; the next chord replaces them
 *          held    ENV held 0.6 s: HALF SPEED on / off (as the M4000D's switch): the motor at half speed, the tapes an
 *                  octave down and twice as long, its wow and flutter slower; it slows down and speeds up in ~0.4 s
 *   SAVE   PRESETS eight squares, two rows of four: KNOB 1 the SLOT, SEL held 0.6 s loads it, SAVE held saves the sound there;
 *                  SAVE again: back to the page before (the settings save themselves)
 *   OCT- OCT+
 *   USB-MIDI notes in (SETUP > MIDI's CHANNEL), sustain pedal, mod wheel = the vibrato's DEPTH, pitch bend = the motor (+-2 semitones)
 *   SMK-37 (BOARD_SMK37, SMK37.md): the 37 keys with velocity, the pads, faders, wheels and pedal on top: mel_smk.h
 *
 * The sound: mel_fx.c (the tape, then EQ, VIBRATO, ECHO, REVERB). The screen: mel_ui.c. ARP and SEQ:
 * mel_seq.c. The tapes: firmware/gen/mel_tapes.h (tools/gen_tapes.py): block ADPCM (Erik37's format) at 11025 Hz, a root every 3-4 semitones
 * (the flute as IMA ADPCM, kind 3: release 1.0's tapes, low-passed as the others since 2026-11-19; the piano: six keys of the Salamander Grand as Erik37 plays them,
 * 6-bit block ADPCM, kind 4, at 22050 Hz, MEL_RATE, darkening as it rings; kind 2, 8-bit PCM packed, was the sax's, out since 2026-11).
 * kind 4: a header byte as kind 0's, then 32 6-bit codes (four in three bytes); 4 bits hissed under the piano's notes.
 * Integers only (no FPU, no libgcc): docs/RULES.md. */
#define APP_NAME "MEL"
#define SMK_MASTER_FADER 4                      /* (SMK-37: the fourth fader is the volume, not K1: mel_smk.h) */
#define CV_MAX (240u * 124u)                    /* the stage is the biggest canvas */
#define APP_OUT_SC 4                            /* 4 bits below Q15 from the voices to the DAC (platform.c): at Q15 the
                                                 * rounding hissed at the end of the notes and under LOFI, ECHO and REVERB
                                                 * (heard on the SMK-37, 2026-11-18) */
#include "platform.c"
static inline int32_t mulq(int32_t x, int32_t m, uint32_t sh)   /* x * m >> sh (sh >= 8) without overflow: m < 2^15, |x| < 2^23 */
{
    return (((x >> 8) * m) >> (sh - 8)) + (((x & 255) * m) >> sh);
}
static inline int32_t mulqz(int32_t x, int32_t m, uint32_t sh)   /* the same, toward zero (as tz: no DC creeps in) */
{
    int32_t r = mulq(x < 0 ? -x : x, m < 0 ? -m : m, sh);
    return (x < 0) != (m < 0) ? -r : r;
}

typedef struct {
    uint32_t off, n, ls, ck;                    /* byte offset in MEL_DATA, samples, loop start, first checkpoint */
    uint8_t root, lo, hi;                       /* MIDI notes */
    uint8_t sh;                                 /* its rate: MEL_RATE >> sh (tape time stays in MEL_RATE samples) */
    uint8_t kind;                               /* 0 a tape (ADPCM); (1: SLOOP's SAMPLE engine, LOFI KEYS, gone); 2 a tape as
                                                 * 8-bit PCM, packed, at gain / 32; 3 a tape as IMA ADPCM; 4 as 0 in 6 bits, at gain / 32 */
    uint8_t gain;                               /* its level, Q5 */
    uint8_t lidx;                               /* (unused: 0) */
    uint16_t dk, d1k, pk;                       /* a sound that dies away (dk 0: it does not): its decay per tape
                                                 * sample (Q24) and per 1024 (Q15), from its peak (sample pk) */
    int16_t lpred;                              /* its brightness floor, the one-pole (Q15) a note darkens to (0: it
                                                 * does not darken) */
} mel_zone_t;
#include "mel_tapes.h"
#include "mel_sprites.h"
#include "mel_fonts.h"

/* ---- the sound (the audio ISR: no flash writes, no screen) */
#define NV 12u                                  /* voices */
#define SUB 32u                                 /* frames between envelope / pitch updates */
#define ONE (1 << 24)                           /* the envelope's full level */
#define TAPE_LEN (8u * MEL_RATE)                /* 8 s of tape, in tape samples */
#define REWIND (8u * HALF_FRAMES * MEL_RATE / FS)   /* back at 8 x the speed: an 8 s tape in 1 s */
#define K_END 19000                             /* the end of a tape (8 SEC): gone in ~12 ms */
#define G_TAPE 21500                            /* a tape's level, Q15 (the sets are all as loud: gen_tapes.py) */

static const int16_t IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
    4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767};
static const int8_t IMA_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

typedef struct {                                /* a head on a tape: the decoder and the interpolator (block ADPCM: pred
                                                 * and idx are its last two samples) */
    const mel_zone_t *z;
    const uint8_t *d;                           /* its zone's samples (MEL_DATA, or MEL_XDATA: the free flash) */
    uint32_t pos, frac;                         /* next sample to decode; where we are between s[1] and s[2], Q16 */
    uint32_t blk;                               /* (kind 2) the byte of its block, from the zone's start */
    int32_t pred, idx, gain, s[4];              /* the last four samples (4-point Hermite between the middle two) */
    int32_t dg;                                 /* a sound that dies away: how far it has, 0..ONE */
    int32_t lp;                                 /* (a zone that darkens) its brightness one-pole */
    int32_t bk;                                 /* (a zone that darkens) that one-pole's coefficient now, Q15: 3 x the floor at the strike,
                                                 * from 0.1 s darkening to the zone's floor (lpred) in ~0.5 s, as Erik37's */
    uint32_t age;                               /* (a zone that darkens) frames since the strike */
    int32_t up, u1, u2;                         /* a note well above its tape's root: two one-poles (coefficient up,
                                                 * Q15; 0: none) at the tape's own band, so the hiss and breath its
                                                 * speeding up raised above it go (blind test, 2026-10-30) */
} head_t;

static struct {
    volatile uint32_t trig;                     /* main: + 1 = (re)start on note, from where its tape is */
    volatile uint8_t note, gate;                /* main: the note; held (key, MIDI, HOLD or pedal) */
    volatile uint8_t busy;                      /* ISR: the voice has its note (sounding, or a held key at the end of its tape) */
    uint8_t pnote;                              /* ISR: the note it sounds (taken for another one: the old one, fading) */
    volatile int32_t amp;                       /* ISR: the level now, 0..ONE */
    uint32_t seen, age;                         /* ISR: the last trig; main: when it started (stealing) */
    uint8_t ended, set, layer;                  /* ISR: the tape ran out; the sound its heads read (layer 0: none) */
    int8_t loct;                                /* ISR: the layer's octave */
    int32_t det, drift;                         /* ISR: this key's own pitch; the voice's slow wander (DRIFT) */
    head_t h, h2;                               /* the sound (PRESETS) and the layer (SEL) */
#if BOARD_SMK37
    int32_t velg;                               /* main: the key's velocity, the tape's level (Q15, mel_smk.h) */
#endif
} voice[NV];
static volatile uint32_t tpos[128];             /* ISR: where each key's tape is, tape samples from its start */

static volatile uint8_t p_sound, p_tape8, p_layer;   /* main -> ISR (one writer each); layer 0 off, else sound + 1 */
static volatile int32_t p_tune16, p_bend16, p_drift, p_mod, p_atk, p_relk, p_loct, p_ldet16, p_ga, p_gb;
static volatile uint8_t p_half;                 /* main -> ISR: HALF SPEED */
static int32_t motor16;                         /* ISR: the motor's speed, 0 (full) .. -19200 (half: an octave, 1/16 cents) */
static volatile int32_t p_reel16;               /* main -> ISR: the hand on the reel (SELECT), where it pulls, 1/16 cents */
static volatile uint8_t p_flick;                /* main -> ISR: its flicks so far (a change: a new one) */
static volatile int8_t p_flick_dir;             /* .. the last one's way */
static volatile int32_t reel16;                 /* ISR -> screen: the reel's pull now (with its inertia), 1/16 cents */

static int32_t sine(uint32_t ph)                /* a full cycle over 2^32 -> -32767..32767 (Dinghy's parabola) */
{
    int32_t x = (int32_t)ph >> 16, ax = x < 0 ? -x : x, y, ay;
    y = (x * (32768 - ax)) >> 13;
    ay = y < 0 ? -y : y;
    y += ((((y * ay) >> 15) - y) * 7373) >> 15;
    return y > 32767 ? 32767 : y < -32767 ? -32767 : y;
}
static uint32_t rnd_state = 0x2545F491u;
static uint32_t rnd(void)                       /* xorshift32 (ISR only) */
{
    uint32_t x = rnd_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rnd_state = x;
}

/* 1/16 cents -> tape samples per output frame, Q16 */
static uint32_t step_of(int32_t c16)
{
    uint32_t u, c, f, oct, r, p;
    if (c16 < -4799 * 16) c16 = -4799 * 16;
    if (c16 > 4799 * 16) c16 = 4799 * 16;
    u = (uint32_t)(c16 + 4800 * 16);
    c = u >> 4;
    f = u & 15u;
    oct = c / 1200u;
    r = c % 1200u;
    p = MEL_POW2[r] + (((MEL_POW2[r + 1u] - MEL_POW2[r]) * f) >> 4);    /* 2^(r/1200), Q30 */
    p = ((p >> 14) * MEL_RATE_Q16) >> 16;      /* x MEL_RATE / 44100, Q16 (32-bit: no 64-bit shift, no libgcc) */
    return oct >= 4u ? p << (oct - 4u) : p >> (4u - oct);
}

static const mel_zone_t *zone_of(uint32_t set, uint32_t note)
{
    uint32_t i, z0 = MEL_SET_Z0[set], nz = MEL_SET_NZ[set];
    for (i = 0; i + 1u < nz; i++)
        if (note <= MEL_ZONE[z0 + i].hi)
            break;
    return &MEL_ZONE[z0 + i];
}

/* a tape (kind 0): block ADPCM, the format of genkigenki's Erik37 (erk_codec.h, MPL-2.0): 32 samples in 17 bytes, a
 * header (filter << 4 | shift), then 4-bit residuals, low nibble first: s = ((c1 s1 + c2 s2 + 32) >> 6) + q 2^shift */
static const int8_t BLK_FILT[16][2] = {
    {0, 0}, {60, 0}, {122, -60}, {115, -52}, {126, -63}, {124, -61}, {118, -58}, {108, -52},
    {98, -55}, {88, -50}, {76, -46}, {60, -40}, {40, -36}, {16, -32}, {30, 0}, {-30, -24}};
static int32_t adpcm_next(head_t *h)
{
    const mel_zone_t *z = h->z;
    uint32_t b, code;
    int32_t step, vd, p;
    if (z->kind == 2u) {                        /* 8-bit PCM, packed (gen_tapes.py pack8); pred, idx: the last two samples */
        const uint8_t *blk = &h->d[h->blk];
        uint32_t hd = blk[0], w = hd & 15u, bit = (h->pos & 15u) * w;
        b = (uint32_t)(blk[1u + (bit >> 3)] | blk[2u + (bit >> 3)] << 8) >> (bit & 7u);
        p = ((BLK_FILT[hd >> 4][0] * h->pred + BLK_FILT[hd >> 4][1] * h->idx + 32) >> 6)
            + ((int32_t)(b << (32u - w)) >> (32u - w));
        h->idx = h->pred;
        h->pred = p;
        if (++h->pos >= z->n) {                 /* the loop: its state, the entry after the last checkpoint */
            uint32_t ck = MEL_CKS[z->ck + z->n / MEL_CK];
            h->pos = z->ls;
            h->pred = (int8_t)ck;
            h->idx = (int8_t)(ck >> 8);
            h->blk = ck >> 16;
        } else if (!(h->pos & 15u))
            h->blk += 1u + 2u * w;
        return p * 256;
    }
    if (z->kind == 4u) {                        /* 6-bit block ADPCM (the piano): 32 samples in 25 bytes */
        const uint8_t *blk = &h->d[(h->pos >> 5) * 25u];
        uint32_t bit = (h->pos & 31u) * 6u, hd = blk[0];
        b = (uint32_t)(blk[1u + (bit >> 3)] | blk[2u + (bit >> 3)] << 8) >> (bit & 7u);
        code = b & 63u;
        p = ((BLK_FILT[hd >> 4][0] * h->pred + BLK_FILT[hd >> 4][1] * h->idx + 32) >> 6)
            + ((int32_t)(code ^ 32u) - 32) * (1 << (hd & 15u));
        h->idx = h->pred;
        h->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
        if (++h->pos >= z->n) {
            uint32_t ck = MEL_CKS[z->ck + z->ls / MEL_CK];
            h->pos = z->ls;
            h->pred = (int16_t)(ck & 0xFFFFu);
            h->idx = (int16_t)(ck >> 16);
        }
        return h->pred;
    }
    if (z->kind == 0u) {                        /* block ADPCM; pred, idx: the last two samples */
        const uint8_t *blk = &h->d[(h->pos >> 5) * 17u];
        uint32_t i = h->pos & 31u, hd = blk[0];
        b = blk[1u + (i >> 1)];
        code = i & 1u ? b >> 4 : b & 15u;
        p = ((BLK_FILT[hd >> 4][0] * h->pred + BLK_FILT[hd >> 4][1] * h->idx + 32) >> 6)
            + ((int32_t)(code ^ 8u) - 8) * (1 << (hd & 15u));
        h->idx = h->pred;
        h->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
        if (++h->pos >= z->n) {                 /* the loop: back to its start, with the checkpoint's state there */
            uint32_t ck = MEL_CKS[z->ck + z->ls / MEL_CK];
            h->pos = z->ls;
            h->pred = (int16_t)(ck & 0xFFFFu);
            h->idx = (int16_t)(ck >> 16);
        }
        return h->pred;
    }
    b = h->d[h->pos >> 1];
    code = h->pos & 1u ? b >> 4 : b & 15u;
    step = IMA_STEP[h->idx];
    vd = step >> 3;
    if (code & 4u) vd += step;
    if (code & 2u) vd += step >> 1;
    if (code & 1u) vd += step >> 2;
    p = h->pred + (code & 8u ? -vd : vd);
    h->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    h->idx += IMA_IDX[code & 7u];
    h->idx = h->idx < 0 ? 0 : h->idx > 88 ? 88 : h->idx;
    if (++h->pos >= z->n) {                     /* the loop: back to its start, with the decoder's state there */
        uint32_t ck = MEL_CKS[z->ck + z->ls / MEL_CK];
        h->pos = z->ls;
        h->pred = z->kind == 3u ? (int16_t)(ck & 0xFFFFu) : z->lpred;
        h->idx = z->kind == 3u ? (int32_t)(ck >> 16) : z->lidx;
    }
    return h->pred;
}

/* The tapes in the free flash (gen_tapes.py XZONE: the violins). On the FM-1 MEL_XDATA is not in the app but at flash
 * 0x97000 (app.ld .xzone), where the update loader writes it from the package; what is there may be something else
 * (another firmware's data, an install that left it out): it plays only if its head and CRC32 are the ones this build
 * was made with (mel_x_check, at boot), else its zones sound silent. */
#if MEL_XLEN
static uint8_t mel_x_ok;
static void mel_x_check(void)
{
    static const uint8_t HEAD[16] = {'M', 'E', 'L', 'X', MEL_XLEN & 255u, MEL_XLEN >> 8 & 255u, MEL_XLEN >> 16 & 255u,
                                     MEL_XLEN >> 24, MEL_XCRC & 255u, MEL_XCRC >> 8 & 255u, MEL_XCRC >> 16 & 255u,
                                     MEL_XCRC >> 24, 'T', 'A', 'P', 'E'};
    const volatile uint8_t *x = MEL_XDATA;      /* (read as it is in the flash: not as the compiler knows it) */
    uint32_t i, k, c = 0xFFFFFFFFu;
    for (i = 0; i < 16u; i++)
        if (x[i] != HEAD[i])
            return;
    for (i = 0; i < MEL_XLEN; i++) {
        c ^= x[16u + i];
        for (k = 0; k < 8u; k++)
            c = c >> 1 ^ (0xEDB88320u & -(c & 1u));
    }
    mel_x_ok = ~c == MEL_XCRC;
}
#endif
static const uint8_t *zone_data(const mel_zone_t *z)
{
#if MEL_XLEN
    if (z->off & MEL_XOFF)
        return mel_x_ok ? &MEL_XDATA[16u + (z->off & ~MEL_XOFF)] : MEL_DATA;   /* (not there: silent, gain 0) */
#endif
    return &MEL_DATA[z->off];
}

/* put a head on tape t samples in (MEL_RATE's; past the end of the recording: round its loop) */
static void head_start(head_t *h, const mel_zone_t *z, uint32_t t, int32_t gain, uint32_t note, uint32_t upcut)
{
    uint32_t p, k, ck;
    t >>= z->sh;                                /* (in the zone's own samples from here) */
    p = t < z->n ? t : z->ls + (t - z->ls) % (z->n - z->ls);
    h->z = z;
    h->d = zone_data(z);
#if MEL_XLEN
    if ((z->off & MEL_XOFF) && !mel_x_ok)
        gain = 0;
#endif
    k = p / MEL_CK;
    ck = MEL_CKS[z->ck + k];
    h->pos = k * MEL_CK;
    if (z->kind == 2u) {
        h->pred = (int8_t)ck;
        h->idx = (int8_t)(ck >> 8);
        h->blk = ck >> 16;
    } else {
        h->pred = (int16_t)(ck & 0xFFFFu);
        h->idx = z->kind && z->kind != 4u ? (int32_t)(ck >> 16) : (int16_t)(ck >> 16);   /* (IMA: its step index; blocks: s2) */
    }
    h->frac = 0;
    h->gain = gain;
    h->dg = ONE;
    if (z->dk) {                                /* restarted mid-tape: as quiet as the tape is there */
        uint32_t rem = t > z->pk ? t - z->pk : 0;
        int32_t dg = ONE;
        for (; rem >= 1024u && dg > 4096; rem -= 1024u)
            dg = (dg >> 15) * z->d1k;
        h->dg = dg;
    }
    h->s[1] = h->s[0] = adpcm_next(h);
    h->s[2] = adpcm_next(h);
    h->s[3] = adpcm_next(h);
    h->lp = 0;
    h->bk = z->lpred ? (z->lpred * 3 > 32767 ? 32767 : z->lpred * 3) : 32767;   /* (a piano: tempered from the start) */
    h->age = 0;
    h->up = upcut && note > z->root + 2u ? (z->sh ? 17830 : 25900) : 0;   /* (5.5 kHz: an 11025 Hz tape's band) */
    h->u1 = h->u2 = 0;
}

static uint32_t layer_note(uint32_t note, int32_t oct)   /* the layer's note, OCTAVE away */
{
    int32_t n = (int32_t)note + 12 * oct;
    return (uint32_t)(n < 0 ? 0 : n > 127 ? 127 : n);
}
static void voice_head(uint32_t vi)             /* the heads on the current sound's and layer's tracks, where the tape is */
{
    uint32_t st = p_sound % MEL_NSETS, ly = p_layer, note = voice[vi].pnote;
    int32_t g = G_TAPE;                         /* every key as loud (a level of its own per key, as a Mellotron's
                                                 * tapes, was heard as jumps), but the flute's, as release 1.0 */
    if (MEL_ZONE[MEL_SET_Z0[st]].kind == 3u)
        g = (G_TAPE * (32768 + ((int32_t)((note * 2654435761u >> 8) & 0xFFu) - 128) * 30)) >> 15;
#if BOARD_SMK37
    g = (g * voice[vi].velg) >> 15;             /* (the SMK's velocity: how hard the head meets the tape) */
#endif
    voice[vi].set = (uint8_t)st;
    voice[vi].layer = (uint8_t)ly;
    voice[vi].loct = (int8_t)p_loct;
    head_start(&voice[vi].h, zone_of(st, note), tpos[note], g, note, MEL_SET_UPCUT[st]);
    if (ly)                                     /* (the same tape, another track: as the M400's A B C) */
        head_start(&voice[vi].h2, zone_of((ly - 1u) % MEL_NSETS, layer_note(note, p_loct)), tpos[note], g,
                   layer_note(note, p_loct), MEL_SET_UPCUT[(ly - 1u) % MEL_NSETS]);
}

static int struck(void)                        /* the piano or the vibraphone on either track: a key strikes anew */
{
    uint32_t ly = p_layer;
    return MEL_SET_STRUCK[p_sound % MEL_NSETS] || (ly && MEL_SET_STRUCK[(ly - 1u) % MEL_NSETS]);
}
static void voice_start(uint32_t vi)
{
    uint32_t note = voice[vi].note, hsh = note * 2654435761u;
    voice[vi].pnote = (uint8_t)note;
    voice[vi].det = (int32_t)(hsh >> 24) - 128;   /* this key's tape: its own tuning (DRIFT) */
    if (struck())
        tpos[note] = 0;                         /* the piano, the vibraphone (either track): a new strike, its tape from
                                                 * the start, as loud as the first (the vibraphone went on where its
                                                 * tape had died away to: under the pedal, quieter and quieter) */
    voice_head(vi);
    voice[vi].amp = 0;
    voice[vi].ended = p_tape8 && tpos[note] >= TAPE_LEN;
    voice[vi].busy = 1;
}

/* the bus a tape plays on: 1, low-passed (tape_lp), the flute's too (its images above 5.5 kHz: a blind duel,
 * 2026-11-19, put any low-pass over none, and none of four low-passes over another) */
#define TAPE_BUS(z) ((z)->sh != 0u)

/* the head's samples into acc (n frames), at gm (Q15) of its level (and, a sound that dies away, as far as it has);
 * step and t, the tape samples it read: MEL_RATE's. A tape: 4-point Hermite (smooth: none of linear's fizz) */
static uint32_t head_run(head_t *h, uint32_t step, int32_t *acc, uint32_t n, int32_t gm, uint32_t t)
{
    uint32_t i, ran = 0, frac = h->frac, sh = h->z->sh;
    int32_t a = h->s[0], b = h->s[1], c = h->s[2], d = h->s[3], g = (h->gain * gm) >> 15;
    step >>= sh;                                /* (the zone's own samples from here) */
    t >>= sh;
    if (h->z->dk)
        g = (g * (h->dg >> 9)) >> 15;
    if (h->z->kind == 2u || h->z->kind == 4u)
        g = (g * h->z->gain) >> 5;              /* (PCM: stored near full scale, its level here; 6-bit: its level on top,
                                                 * up to 2 x: g * y stays inside 31 bits) */
    if (h->z->lpred && (h->age += n) > FS / 10u)   /* the brightness: from 0.1 s ~0.5 s to the floor (per 32 frames) */
        h->bk -= ((h->bk - h->z->lpred) * 95) >> 16;
    for (i = 0; i < n; i++) {
        int32_t t, c1, c2, c3, y;
        frac += step;
        while (frac >= 65536u) {
            frac -= 65536u;
            a = b;
            b = c;
            c = d;
            d = adpcm_next(h);
            ran++;
        }
        t = (int32_t)(frac >> 4);               /* Q12 */
        c1 = (c - a) >> 1;
        c2 = a - ((5 * b) >> 1) + 2 * c - (d >> 1);
        c3 = ((d - a) >> 1) + ((3 * (b - c)) >> 1);
        y = ((((((c3 * t) >> 12) + c2) * t >> 12) + c1) * t >> 12) + b;
        if (h->up) {                            /* (well above its root: the tape's own band) */
            int32_t e = (y - h->u1) * h->up;
            h->u1 += (e + ((e >> 31) & 32767)) >> 15;
            e = (h->u1 - h->u2) * h->up;
            h->u2 += (e + ((e >> 31) & 32767)) >> 15;
            y = h->u2;
        }
        if (h->z->lpred) {                      /* (the piano's brightness one-pole) */
            int32_t e = (y - h->lp) * h->bk;   /* (|y - lp| < 2^16: no overflow; toward zero, as tz) */
            h->lp += (e + ((e >> 31) & 32767)) >> 15;
            y = h->lp;
        }
        acc[i] += (y * g) >> (15 - APP_OUT_SC);
    }
    h->frac = frac;
    h->s[0] = a;
    h->s[1] = b;
    h->s[2] = c;
    h->s[3] = d;
    if (h->z->dk && t > h->z->pk)               /* the vibraphone: it dies away as the tape runs */
        h->dg -= ((h->dg >> 12) * (int32_t)(ran * h->z->dk)) >> 12;
    return ran << sh;
}

/* the tapes (11025 Hz) and the 22050 Hz zones go to two buses: the tapes' is low-passed (tape_lp) after the heads'
 * Hermite, whose images of an 11025 Hz tape (-31 dB above 5.6 kHz) were heard as grain from the first moment */
static void voice_sub(uint32_t vi, int32_t *mix, int32_t *mixt, int32_t g16, int32_t drift, int32_t atk, int32_t relk)
{
    int32_t acc[2][SUB], a0, a1, a, da, c16;
    uint32_t i, ran, note;
    int steal = voice[vi].trig != voice[vi].seen && voice[vi].busy && voice[vi].amp > 0;   /* taken while it sounds */
    if (!steal && (voice[vi].trig != voice[vi].seen || (!voice[vi].busy && voice[vi].gate))) {
        voice[vi].seen = voice[vi].trig;
        voice_start(vi);
    }
    if (!voice[vi].busy)
        return;
    note = voice[vi].pnote;
    a0 = voice[vi].amp;
    if (steal)                                  /* the old note out in 4 SUBs (~3 ms), then the new one starts: cut
                                                 * at once, a stolen voice clicked */
        a1 = a0 - (ONE >> 2) < 0 ? 0 : a0 - (ONE >> 2);
    else if (voice[vi].gate && !voice[vi].ended)
        a1 = a0 + atk > ONE ? ONE : a0 + atk;  /* the head meets the tape (ATTACK) */
    else {
        a1 = a0 - (((a0 >> 8) * (voice[vi].ended ? K_END : relk)) >> 8) - 64;
        if (a1 < 0) a1 = 0;
    }
    if (!a0 && !a1) {
        if (!voice[vi].gate)
            voice[vi].busy = 0;                 /* gone (a held key at the end of its tape keeps its voice) */
        return;
    }
    if (voice[vi].set != p_sound % MEL_NSETS || voice[vi].layer != p_layer || voice[vi].loct != p_loct)
        voice_head(vi);                         /* a selector moved: the heads follow at once */
    voice[vi].drift += (int32_t)(rnd() >> 29) - 4;   /* a slow wander (~0.7 s) */
    voice[vi].drift -= voice[vi].drift >> 10;
    c16 = g16 + voice[vi].det * drift / 32 + ((voice[vi].drift * drift) >> 6);   /* DRIFT: keys +-25 ct, wander +-9 ct */
    for (i = 0; i < SUB; i++)
        acc[0][i] = acc[1][i] = 0;
    if (voice[vi].layer) {                      /* the sound and the layer, MIX between them */
        uint32_t ln = layer_note(note, voice[vi].loct);
        ran = head_run(&voice[vi].h, step_of(((int32_t)note - voice[vi].h.z->root) * 1600 + c16),
                       acc[TAPE_BUS(voice[vi].h.z)], SUB, p_ga, tpos[note]);
        head_run(&voice[vi].h2, step_of(((int32_t)ln - voice[vi].h2.z->root) * 1600 + c16 + p_ldet16),
                 acc[TAPE_BUS(voice[vi].h2.z)], SUB, p_gb, tpos[note]);
    } else
        ran = head_run(&voice[vi].h, step_of(((int32_t)note - voice[vi].h.z->root) * 1600 + c16),
                       acc[TAPE_BUS(voice[vi].h.z)], SUB, 32767, tpos[note]);
    da = (a1 - a0) / (int32_t)SUB;
    for (a = a0, i = 0; i < SUB; i++, a += da) {
        mix[i] += mulq(acc[0][i], a >> 9, 15);     /* (x * m >> 15 for x past 2^16: APP_OUT_SC's bits) */
        mixt[i] += mulq(acc[1][i], a >> 9, 15);
    }
    voice[vi].amp = a1;
    if (tpos[note] + ran >= TAPE_LEN) {
        tpos[note] = TAPE_LEN;                  /* (without 8 SEC the tape loops; it rewinds 8 s at most) */
        if (p_tape8)
            voice[vi].ended = 1;
    } else
        tpos[note] += ran;
}

static int32_t sat_f(int32_t x)                 /* the saturation, 2 x full scale -> full scale, at APP_OUT_SC's finer scale */
{
    uint32_t a = (uint32_t)(x < 0 ? -x : x), i, f;
    int32_t y;
    if (a >= (65536u << APP_OUT_SC))
        y = 32767 << APP_OUT_SC;
    else {
        i = a >> (8 + APP_OUT_SC);
        f = a & ((256u << APP_OUT_SC) - 1u);
        y = ((int32_t)MEL_SAT[i] << APP_OUT_SC) + ((((int32_t)MEL_SAT[i + 1u] - (int32_t)MEL_SAT[i]) * (int32_t)f) >> 8);
    }
    return x < 0 ? -y : y;
}

#include "mel_fx.c"

/* the tapes' bus low-passed: a 4-pole Butterworth at 5 kHz (two biquads, Q12, direct form I, rounded), what the
 * heads' Hermite leaves above an 11025 Hz tape's band taken out */
static void tape_lp(int32_t *x, uint32_t n)
{
    static const int16_t C[2][5] = {{311, 621, 311, -3865, 1012}, {398, 797, 398, -4959, 2457}};   /* b0 b1 b2 a1 a2 */
    static int32_t st[2][4];                     /* x1 x2 y1 y2 */
    uint32_t i, k;
    for (k = 0; k < 2u; k++) {
        int32_t x1 = st[k][0], x2 = st[k][1], y1 = st[k][2], y2 = st[k][3];
        for (i = 0; i < n; i++) {
            int32_t v = x[i], y = (C[k][0] * v + C[k][1] * x1 + C[k][2] * x2 - C[k][3] * y1 - C[k][4] * y2 + 2048) >> 12;
            x2 = x1; x1 = v; y2 = y1; y1 = y;
            x[i] = y;
        }
        st[k][0] = x1; st[k][1] = x2; st[k][2] = y1; st[k][3] = y2;
    }
}

static void app_audio(int32_t *out, uint32_t n)
{
    static int32_t mix[HALF_FRAMES], mixt[HALF_FRAMES], act;
    static uint8_t held[128];
    int32_t drift = (p_drift * (32767 - lofi_bp)) >> 15, atk = p_atk, relk = p_relk, sum = 0;   /* (no LOFI: in tune) */
    uint32_t v, i, b;
    if (n > HALF_FRAMES)
        n = HALF_FRAMES;
    for (i = 0; i < n; i++)
        mix[i] = mixt[i] = 0;
    fx_block();
    for (b = 0; b < n; b += SUB) {              /* the motor (the same for every tape), then every voice */
        int32_t g16;
        motor16 += p_half ? (motor16 > -19200 + 35 ? -35 : -19200 - motor16)   /* HALF SPEED: ~0.4 s to get there */
                          : (motor16 < -35 ? 35 : -motor16);
        {                                       /* the reel: pulled at once, let go it comes back (~0.2 s) */
            int32_t t = p_reel16, a = t < 0 ? -t : t, r = reel16 < 0 ? -reel16 : reel16;
            reel16 += (t - reel16) >> (a > r ? 4 : 8);
        }
        g16 = p_tune16 + p_bend16 + fx_pitch16() + motor16 + reel16;
        for (v = 0; v < NV; v++)
            voice_sub(v, mix + b, mixt + b, g16, drift, atk, relk);
    }
    for (i = 0; i < n; i++)
        mixt[i] >>= APP_OUT_SC;                 /* (the tapes' bus at Q15: its filter's products) */
    tape_lp(mixt, n);                           /* (the tapes' bus, its images gone) */
    for (i = 0; i < n; i++)
        mix[i] += mixt[i] << APP_OUT_SC;
    for (i = 0; i < 128u; i++)                  /* the tapes not held run back */
        held[i] = 0;
    for (v = 0; v < NV; v++) {
        if (voice[v].busy) {
            held[voice[v].pnote] = 1;
            sum += voice[v].amp >> 9;
        }
    }
    for (i = 0; i < 128u; i++)
        if (!held[i] && tpos[i])
            tpos[i] = tpos[i] > REWIND ? tpos[i] - REWIND : 0;
    act += ((sum > 32767 ? 32767 : sum) - act) >> 2;
    fx_run(mix, out, n, act);
}

/* ---- notes (main loop): a note sounds while anything holds it */
enum { S_KEY = 1, S_MIDI = 2, S_LATCH = 4, S_PED = 8, S_ARP = 16, S_SEQ = 32 };   /* (ARP, SEQ: mel_seq.c) */
static uint8_t src[128];
#if BOARD_SMK37
static uint8_t smk_note_vel[128], smk_vel_last = 100;   /* the velocity each note was struck with (keys, MIDI) */
static uint32_t smk_vsens;                      /* SETUP's VELOCITY (apply) */
static uint8_t smk_solo;                        /* pad 7 / 15 held: only the sound (1) or only the layer (2) heard */
static void smk_init(void);
#endif
static uint32_t ages;

static uint32_t t_hit;                          /* (the screen) when a note last started: the ECHO's and REVERB's graphs */
static void note_on(uint32_t note)
{
    uint32_t v, pick = 0, best = 0xFFFFFFFFu;
    int st = struck();
    t_hit = fm1_ms;
    for (v = 0; v < NV && !st; v++)         /* its own voice still sounding: the tape just goes on (the piano, the
                                                 * vibraphone: a new strike in a voice of its own, the last one dying away) */
        if ((voice[v].busy || voice[v].gate) && voice[v].note == note) {
            voice[v].gate = 1;
            voice[v].age = ++ages;
            return;
        }
    for (v = 0; v < NV; v++) {                  /* else a free voice, else the oldest released, else the oldest */
        uint32_t score = voice[v].gate ? 0x80000000u + voice[v].age      /* (gate: taken, maybe not started yet) */
                       : voice[v].busy ? 0x40000000u + voice[v].age : 0u;
        if (score < best) { best = score; pick = v; }
    }
    voice[pick].note = (uint8_t)note;
    voice[pick].age = ++ages;
#if BOARD_SMK37
    {                                           /* a key or MIDI: its velocity; ARP: the last one struck; SEQ: all of
                                                 * it (what is played now is not the pattern's) */
        uint32_t vel = src[note] & (S_KEY | S_MIDI) ? smk_note_vel[note] : src[note] & S_SEQ ? 127u : smk_vel_last;
        vel = vel < 1u ? 1u : vel > 127u ? 127u : vel;   /* VELOCITY: how far down the softest goes, even in dB (100%:
                                                          * 40 dB, 50%: 20; 0: every key as loud, as on the FM-1) */
        voice[pick].velg = (int32_t)exp2_neg(smk_vsens * (127u - vel) * 4354u / 126u);

    }
#endif
    voice[pick].trig++;
    voice[pick].gate = 1;
}
static void note_off(uint32_t note)
{
    uint32_t v;
    for (v = 0; v < NV; v++)
        if (voice[v].note == note)
            voice[v].gate = 0;
}
static void src_set(uint32_t note, uint32_t set_b, uint32_t clr_b)
{
    uint32_t was, now;
    if (note > 127u) return;
    was = src[note];
    now = (was | set_b) & ~clr_b;
    src[note] = (uint8_t)now;
    if (!was && now) note_on(note);
    else if (was && !now) note_off(note);
    else if (now & ~was & ~(uint32_t)(S_LATCH | S_PED) && struck())
        note_on(note);                          /* the piano, the vibraphone: a key played again under the pedal or HOLD
                                                 * strikes it */
}
static int quiet(void)
{
    uint32_t v;
    for (v = 0; v < NV; v++)
        if (voice[v].busy) return 0;
    return 1;
}

/* ---- the parameters: every knob of every page, with its range, its default and its step */
enum {
    P_SOUND, P_OCT,
    P_TONE, P_PITCH, P_ATK, P_REL,              /* PLAY */
    P_BSND, P_BMIX, P_BOCT, P_BDET,             /*       LAYER */
    P_WOW, P_FLUT, P_SAT, P_HISS,               /* LOFI (their pages: CTL; stored in this order) */
    P_AGE, P_DROP, P_DRIFT, P_CRUSH,
    P_VRATE, P_VDEPTH, P_VTONE, P_VMIX,         /* FX: VIBRATO */
    P_ETIME, P_EFB, P_ETONE, P_EMIX,            /*     ECHO */
    P_RSIZE, P_RTONE, P_RTYPE, P_RMIX,          /*     REVERB */
    P_SPK, P_VEL, P_MCH, P_SLOT,                /* SETUP's EQ (the three after it: the old EQ's places; VELOCITY, SETUP's on
                                                 * the SMK-37, in the first; MIDI's CHANNEL in the second, 0 in
                                                 * every older setting: OMNI, as it was; PRESETS' SLOT in the third) */
    P_BPM, P_TUNE, P_LEN, P_LOOK,               /* SETUP */
    P_AMODE, P_ARATE, P_AOCT, P_AGATE,          /* ARP */
    P_SLEN, P_SGATE, P_STEP, P_SWING,           /* SEQ */
    P_PMODE,                                    /* SETUP: SOUNDS (PLAY: each sound its own, or one for all) */
    P_COLOR,                                    /* SETUP: the screen's colour, the FM-1's buttons' */
    NP
};
static const int16_t PINFO[NP][4] = {           /* lo, hi, default, step */
    {0, MEL_NSETS - 1, 0, 1}, {-2, 2, 0, 1},
    {0, 100, 72, 1}, {-12, 12, 0, 1}, {0, 100, 4, 1}, {0, 100, 18, 1},
    {0, MEL_NSETS, 0, 1}, {0, 100, 50, 1}, {-1, 1, 0, 1}, {0, 30, 0, 1},
    {0, 100, 28, 1}, {0, 100, 22, 1}, {0, 100, 22, 1}, {0, 100, 12, 1},
    {0, 100, 18, 1}, {0, 100, 0, 1}, {0, 100, 30, 1}, {0, 100, 0, 1},
    {0, 100, 80, 1}, {0, 100, 50, 1}, {0, 100, 70, 1}, {0, 100, 100, 1},   /* (VIBRATO: 5.5 Hz, on) */
    {0, 100, 38, 1}, {0, 100, 35, 1}, {0, 100, 45, 1}, {0, 100, 0, 1},
    {0, 100, 55, 1}, {0, 100, 45, 1}, {0, 1, 1, 1}, {0, 100, 34, 1},
    {0, 3, 0, 1}, {0, 100, 50, 1}, {0, 16, 0, 1}, {0, 7, 0, 1},
    {40, 240, 90, 1}, {-50, 50, 0, 1}, {0, 1, 0, 1}, {0, 1, 1, 1},
    {0, 4, 0, 1}, {0, 5, 3, 1}, {1, 3, 1, 1}, {10, 100, 60, 5},
    {1, 16, 16, 1}, {10, 100, 80, 5}, {0, 15, 0, 1}, {0, 100, 0, 5},
    {0, 1, 1, 1},
    {0, 5, 0, 1},
};

#define SET_VER 17u                             /* (16: five sounds, before the VIOLINS (as 11, 12); 13 .. 15: six sounds, the SAX too: 15 E SAX, F PIANO; 14: E PIANO, F SAX; 13: as 14, VELOCITY's place unused; 11, 12: five sounds, before the SAX; 11: the old EQ, LOW MID FREQ HIGH where SPEAKER is; 10: before COLOUR; 7 .. 9: as 10, but the piano's PLAY (7: the
                                                 * tapes', 8, 9: an earlier piano's) starts again from its own) */
#define SET_PIANO 4u                            /* (E: the piano, in every version's settings) */
#define NPLAY 4u                                /* PLAY's TONE PITCH ATTACK RELEASE: each sound its own */
#define NSETS12 5u                              /* the sounds in settings before 13 */
#define NSETS15 6u                              /* the sounds in settings 13 .. 15 (the SAX among them) */
typedef struct {
    uint8_t ver, np, half, rsv;                 /* half: HALF SPEED (a reserved byte before: older settings load, off) */
    int16_t p[NP];
    uint8_t steps[16][4];                       /* the pattern: up to 4 notes a step, 0 = none */
    int16_t play[MEL_NSETS][NPLAY];             /* every sound's PLAY (the one playing: in p, here when it changes) */
} mel_set_t;
typedef struct {                                /* versions 13 .. 15, six sounds (the SAX): they load, the SAX's left out */
    uint8_t ver, np, half, rsv;
    int16_t p[NP];
    uint8_t steps[16][4];
    int16_t play[NSETS15][NPLAY];
} mel_set15_t;
typedef struct {                                /* versions 11, 12, five sounds: they load */
    uint8_t ver, np, half, rsv;
    int16_t p[NP];
    uint8_t steps[16][4];
    int16_t play[NSETS12][NPLAY];
} mel_set12_t;
typedef struct {                                /* versions 7 .. 10, before COLOUR: they load */
    uint8_t ver, np, half, rsv;
    int16_t p[NP - 1u];
    uint8_t steps[16][4];
    int16_t play[NSETS12][NPLAY];
} mel_set10_t;
typedef struct {                                /* version 6, before SOUNDS: it loads, its PLAY every sound's */
    uint8_t ver, np, half, rsv;
    int16_t p[NP - 2u];
    uint8_t steps[16][4];
} mel_set6_t;
static mel_set_t set;
#define PV(i) ((int32_t)set.p[i])
static const char *const N_COLOR[6] = {"MINT", "BLUE", "PURPLE", "ORANGE", "GREY", "BLACK"};
static const uint16_t COLOR_PAL[6][3] = {      /* COLOUR: the screen's lamps, their print on the body, what runs; after
                                                 * the FM-1's buttons (Black & Green and White & Green: MINT; White &
                                                 * Blue; Purple; Orange; White & Grey; Black) */
    {RGB(14, 140, 128), RGB(8, 100, 92), RGB(70, 160, 150)},
    {RGB(58, 98, 150), RGB(40, 72, 116), RGB(120, 150, 190)},
    {RGB(140, 80, 190), RGB(104, 56, 148), RGB(180, 140, 210)},
    {RGB(226, 84, 32), RGB(176, 60, 20), RGB(236, 140, 100)},
    {RGB(70, 86, 100), RGB(52, 64, 76), RGB(140, 152, 164)},
    {RGB(112, 112, 120), RGB(40, 40, 44), RGB(156, 156, 162)}};
static uint16_t c_pal[3];                       /* (the one chosen: mel_ui.c's C_LAMP, C_LAMPT, C_OXIDE2) */

static uint8_t by_lofi, by_fx;                  /* LFO / FX held: LOFI / FX out (not saved: a power-on has them in) */

/* ---- the presets: a sound kept, all that makes it (SOUND, OCTAVE, PLAY, LAYER, LOFI, FX, HALF SPEED, LOFI / FX out),
 * not SETUP, the tempo, ARP or SEQ. A blob each (store.h): saving one never touches the others. All are read at
 * power-on and kept in RAM, so loading one does not stop the sound */
#define NPRE 8u                                 /* (NBLOB of them) */
#define NPREP ((uint32_t)P_RMIX + 1u)           /* (the parameters of a sound come first in the list) */
#define PRE_TAG 0x5250454Du                     /* "MEPR": MEL's (Dinghy's other forks keep blobs here too) */
#define PRE_VER 1u                              /* (another list of sounds or parameters: another version) */
typedef struct {
    uint32_t tag;                               /* 0: an empty slot */
    uint8_t ver, half, by_lofi, by_fx;
    int16_t p[NPREP];
} mel_pre_t;
static mel_pre_t pre[NPRE];
static uint8_t pre_dirty;                       /* bit k: slot k waits for silence to be written */
static int32_t echo_ms(int32_t v) { return 60 + v * v * 940 / 10000; }   /* TIME: finer where it is short */
static void apply(void)                         /* the parameters -> the sound */
{
    int32_t d = PV(P_VDEPTH);
    p_sound = (uint8_t)PV(P_SOUND);
    c_pal[0] = COLOR_PAL[PV(P_COLOR)][0];
    c_pal[1] = COLOR_PAL[PV(P_COLOR)][1];
    c_pal[2] = COLOR_PAL[PV(P_COLOR)][2];
    p_loct = PV(P_BOCT);                        /* (the octave before the layer: a voice reads them together) */
    p_ldet16 = PV(P_BDET) * 16;
    {
        uint32_t m = (uint32_t)PV(P_BMIX);
#if BOARD_SMK37
        if (smk_solo) m = smk_solo == 1u ? 0u : 100u;   /* (a SOLO pad held) */
#endif
        p_ga = sine(0x40000000u - m * (0x40000000u / 100u));   /* MIX: the same power all the way */
        p_gb = sine(m * (0x40000000u / 100u));
    }
    p_layer = (uint8_t)PV(P_BSND);
    p_tape8 = (uint8_t)PV(P_LEN);
    p_half = set.half;
#if BOARD_SMK37
    smk_vsens = (uint32_t)PV(P_VEL);
#endif
    p_tune16 = PV(P_TUNE) * 16;
    p_drift = PV(P_DRIFT);
    p_atk = (int32_t)MEL_ATK[PV(P_ATK)];
    p_relk = MEL_REL[PV(P_REL)];
    f_tone = MEL_TONE[PV(P_TONE)];
    f_wow = PV(P_WOW);
    f_flut = PV(P_FLUT);
    f_sat = PV(P_SAT);
    f_hiss = PV(P_HISS);
    f_age = PV(P_AGE);
    f_drop = PV(P_DROP);
    f_crush = PV(P_CRUSH);
    f_vinc = (int32_t)MEL_LFO[PV(P_VRATE)];
    f_vdep = d * d * 88 / 10000;
    f_vdk = d;
    f_vtone = MEL_TONE[PV(P_VTONE)];
    f_vmix = PV(P_VMIX) * 327;
    f_etime = (echo_ms(PV(P_ETIME)) * 441 / 10) << 8;
    f_efb = PV(P_EFB) * 320;
    f_etone = MEL_TONE[PV(P_ETONE)];
    f_emix = PV(P_EMIX) * 327;
    f_rtype = PV(P_RTYPE);                      /* REVERB: HALL its gains, PLATE its decay (0.35 .. 0.9); TONE their */
    rv_hall_gains(PV(P_RSIZE) * 127 / 100);     /* low-pass (HALL: Felucca's DAMP 127 .. 0; PLATE: 0.4 .. 1) */
    f_rfb = 11469 + PV(P_RSIZE) * 180;
    f_rdamp = PV(P_RTYPE) ? 13000 + PV(P_RTONE) * 197 : 32767 - (100 - PV(P_RTONE)) * 127 / 100 * 180;
    f_rmix = PV(P_RMIX) * PV(P_RMIX) * 32767 / 10000;   /* (squared: fine where it is little, all wet at 100) */
    f_spk = PV(P_SPK);
    f_by_lofi = by_lofi;
    f_by_fx = by_fx;
}

/* ---- text */
#define KEY0 53u                                /* key 0 = F3 */
#if BOARD_SMK37
#define KEY_VEL(k) (fm1_in.key_vel[SMK_KEY_F3 + (k)])   /* (the SMK's middle keys: keybed 5..31) */
#define UNDO_NOTE(pid, v) smk_undo_note(pid, v)
#else
#define KEY_VEL(k) 100u
#define UNDO_NOTE(pid, v) ((void)0)
#endif
static int black(uint32_t note) { return (0x54Au >> (note % 12u)) & 1u; }
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *put_int(char *p, int32_t v, int sign)
{
    char t[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v) *p++ = '+';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}

/* ---- the pages: a button is a section (a group of pages); its knobs, what they show */
enum { PG_PLAY, PG_LAYER, PG_TAPE, PG_WEAR, PG_VIB, PG_ECHO, PG_VERB, PG_SETUP, PG_EQ, PG_SOUNDS, PG_MIDI, PG_ARP, PG_SEQ,
       PG_PRE, NPG };
enum { G_PLAY, G_LAYER, G_LOFI, G_FX, G_SETUP, G_ARP, G_SEQ, G_PRE, NG };   /* (EDIT: free, for later; the EQ is SETUP's) */
static const uint8_t PG_GROUP[NPG] = {G_PLAY, G_LAYER, G_LOFI, G_LOFI, G_FX, G_FX, G_FX, G_SETUP, G_SETUP, G_SETUP, G_SETUP,
                                      G_ARP, G_SEQ, G_PRE};
static const uint8_t G_FIRST[NG] = {PG_PLAY, PG_LAYER, PG_TAPE, PG_VIB, PG_SETUP, PG_ARP, PG_SEQ, PG_PRE};
static const uint8_t G_COUNT[NG] = {1, 1, 2, 3, 4, 1, 1, 1};
static const char *const G_NAME[NG] = {"PLAY", "LAYER", "LOFI", "FX", "SETUP", "ARP", "SEQ", "PRESETS"};
static const char *const PG_NAME[NPG] = {"PLAY", "LAYER", "TAPE", "WEAR", "VIBRATO", "ECHO", "REVERB", "SETUP", "EQ",
                                         "SOUNDS", "MIDI", "ARP", "SEQ", "PRESETS"};
enum { F_NUM, F_ST, F_DB, F_CT, F_PCT, F_EMS, F_VHZ, F_X, F_STEP, F_BPM, F_SND, F_OCT, F_ENUM };
typedef struct {
    uint8_t pid, fmt;
    const char *name;                           /* 0: no knob there */
    const char *const *names;                   /* F_ENUM */
} ctl_t;
static const char *const N_LEN[2] = {"HELD", "8 SEC"};
static const char *const N_LOOK[2] = {"CLEAN", "TAPE"};
static const char *const N_PMODE[2] = {"SHARED", "OWN"};
static const char *const N_SPK[4] = {"FLAT", "LOWCUT", "BASS+", "HIGHCUT"};   /* (Felucca's, and HIGHCUT) */
static const char *const N_RTYPE[2] = {"HALL", "PLATE"};
static const char *const N_MCH[17] = {"OMNI", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14",
                                      "15", "16"};
static const char *const ARP_MODE[5] = {"UP", "DOWN", "UP+DN", "RANDOM", "PLAYED"};
static const char *const ARP_RATE[6] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const ctl_t CTL[NPG][4] = {
    {{P_TONE, F_NUM, "TONE", 0}, {P_PITCH, F_ST, "PITCH", 0}, {P_ATK, F_NUM, "ATTACK", 0}, {P_REL, F_NUM, "RELEASE", 0}},
    {{P_BSND, F_SND, "SOUND", 0}, {P_BMIX, F_PCT, "MIX", 0}, {P_BOCT, F_OCT, "OCTAVE", 0}, {P_BDET, F_CT, "DETUNE", 0}},
    {{P_WOW, F_NUM, "WOW", 0}, {P_FLUT, F_NUM, "FLUTTER", 0}, {P_DRIFT, F_NUM, "DRIFT", 0}, {P_DROP, F_NUM, "DROPOUT", 0}},
    {{P_SAT, F_NUM, "DRIVE", 0}, {P_AGE, F_NUM, "AGE", 0}, {P_HISS, F_NUM, "HISS", 0}, {P_CRUSH, F_NUM, "CRUSH", 0}},
    {{P_VRATE, F_VHZ, "RATE", 0}, {P_VDEPTH, F_NUM, "DEPTH", 0}, {P_VTONE, F_NUM, "TONE", 0}, {P_VMIX, F_PCT, "MIX", 0}},
    {{P_ETIME, F_EMS, "TIME", 0}, {P_EFB, F_NUM, "REPEATS", 0}, {P_ETONE, F_NUM, "TONE", 0}, {P_EMIX, F_PCT, "MIX", 0}},
    {{P_RSIZE, F_NUM, "SIZE", 0}, {P_RTYPE, F_ENUM, "TYPE", N_RTYPE}, {P_RTONE, F_NUM, "TONE", 0}, {P_RMIX, F_PCT, "MIX", 0}},
    {{P_LEN, F_ENUM, "LENGTH", N_LEN}, {P_LOOK, F_ENUM, "SCREEN", N_LOOK}, {P_COLOR, F_ENUM, "COLOUR", N_COLOR},
#if BOARD_SMK37
     {P_VEL, F_PCT, "VELOCITY", 0}},
#else
     {0, 0, 0, 0}},
#endif
    {{P_SPK, F_ENUM, "SPEAKER", N_SPK}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    {{P_PMODE, F_ENUM, "PLAY", N_PMODE}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    {{P_MCH, F_ENUM, "CHANNEL", N_MCH}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    {{P_AMODE, F_ENUM, "MODE", ARP_MODE}, {P_ARATE, F_ENUM, "RATE", ARP_RATE}, {P_AOCT, F_X, "OCTAVES", 0},
     {P_AGATE, F_PCT, "GATE", 0}},
    {{P_STEP, F_STEP, "STEP", 0}, {P_SLEN, F_NUM, "LENGTH", 0}, {P_SWING, F_PCT, "SWING", 0}, {P_SGATE, F_PCT, "GATE", 0}},
    {{P_SLOT, F_STEP, "SLOT", 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}},
};
static void fmt_val(const ctl_t *c, int32_t v, char *s)   /* a parameter as the plate shows it */
{
    switch (c->fmt) {
    case F_ST: put(put_int(s, v, 1), " st"); break;
    case F_DB: put(put_int(s, v, 1), " dB"); break;
    case F_CT: put(put_int(s, v, 1), " ct"); break;
    case F_PCT: put(put_int(s, v, 0), "%"); break;
    case F_EMS: put(put_int(s, echo_ms(v), 0), " ms"); break;
    case F_VHZ: {
        char *p = put_int(s, MEL_LFO_HZ10[v] / 10, 0);
        *p++ = '.';
        *p++ = (char)('0' + MEL_LFO_HZ10[v] % 10u);
        put(p, " Hz");
        break;
    }
    case F_X: put_int(put(s, "x"), v, 0); break;
    case F_STEP: put_int(s, v + 1, 0); break;
    case F_SND: put(s, v ? MEL_SET_NAME[v - 1] : "OFF"); break;
    case F_OCT: put(put_int(s, v, 1), " oct"); break;
    case F_ENUM: put(s, c->names[v]); break;
    default: put_int(s, v, 0); break;
    }
}

/* ---- what the screen and the clock share */
static uint32_t page, redraw = 0xFFu;           /* redraw bits: 1 header, 2 stage, 4 tapes, 8 plate */
static uint32_t midi_ch_t[16];                  /* when a message last came on each MIDI channel (0: never) */
static uint32_t touched = 99;                   /* the knob turned last (0..3), lit a moment */
static uint32_t t_change, dirty;
static uint8_t hold, pedal, g_last[NG];
static char msg[32];
static uint32_t t_msg;
static const char *pend_what;                   /* a button held for what holding it does: that, in the header, */
static uint32_t pend_t0, pend_len;              /* and how far along (from pend_t0, done at pend_len ms) */
/* the battery (the header's right end): read once a second, smoothed (~8 s), its level by the stock firmware's
 * thresholds (531, 561, 591, as Felucca and GR!MM have them) with a little hysteresis: 0..3 (1..4 bars; 0 blinks),
 * 4 a USB host powers it, -1 no reading (no icon) */
static int32_t bat_lvl = -1;
static void batt_poll(void)
{
    static const int32_t TH[3] = {531, 561, 591};
    static uint32_t t;
    static int32_t sm, lv = -1;
    int32_t b, was = bat_lvl;
    if (t && fm1_ms - t < 1000u) return;
    t = fm1_ms ? fm1_ms : 1u;
    if ((b = batt_raw()) > 0) {
        sm = sm ? sm + (b * 16 - sm) / 8 : b * 16;
        b = sm / 16;
        if (lv < 0) for (lv = 0; lv < 3 && b >= TH[lv]; lv++);
        while (lv < 3 && b >= TH[lv] + 3) lv++;
        while (lv > 0 && b < TH[lv - 1] - 3) lv--;
    }
    bat_lvl = usb_powered() ? 4 : lv;
    if (bat_lvl != was || bat_lvl == 0) redraw |= 1u;   /* (0: it blinks, once a second) */
}
static void say(const char *s) { put(msg, s); t_msg = fm1_ms ? fm1_ms : 1; redraw |= 1u; }
static void changed(uint32_t what)              /* a parameter changed: to the sound, saved soon; what = the knob (99: none) */
{
    apply();
    dirty = 1;
    t_change = fm1_ms;
    redraw |= 2u;
    if (what < 4u) {
        touched = what;
        redraw |= 8u;
    }
}

static void pre_now(mel_pre_t *q)               /* the sound as it is now, as a preset */
{
    uint32_t k;
    q->tag = PRE_TAG;
    q->ver = PRE_VER;
    q->half = set.half;
    q->by_lofi = by_lofi;
    q->by_fx = by_fx;
    for (k = 0; k < NPREP; k++)
        q->p[k] = set.p[k];
}
static int pre_is(const mel_pre_t *q)           /* is it what sounds now? */
{
    uint32_t k;
    if (!q->tag || q->half != set.half || q->by_lofi != by_lofi || q->by_fx != by_fx) return 0;
    for (k = 0; k < NPREP; k++)
        if (q->p[k] != set.p[k]) return 0;
    return 1;
}
#include "mel_seq.c"
#include "mel_ui.c"

/* encoders with a little acceleration: fast turns go further */
/* a knob's clicks, a fast turn of a wide value (range > 32 steps, not names) sped up, as Felucca's accel (ui_input.c,
 * its #52), on sooner (Felucca's from 25 ms a click was slower than MEL's x3 under 50 ms): the speed is the time per
 * click, ACC_RATE / ms -> 60 ms x2, 40 ms x3, 30 ms x4 .. x8 at most (x4 over a range up to 64). Only the longer of
 * this read's and the last one's counts, and only while the turn goes on (both under ACC_GAP) one way: a slow turn, a
 * turn's first two clicks, one quick click alone and a reversal are a step a click */
#define ACC_GAP 62u
#define ACC_RATE 120u
static int32_t turn(uint32_t e, int32_t range)
{
    static uint32_t t[8], ms[8];
    static int8_t way[8];
    int32_t d = fm1_enc_take(e), up = d > 0 ? 1 : -1;
    uint32_t a, i, m = 1;
    e &= 7u;
    if (!d) return 0;
    a = (uint32_t)(d < 0 ? -d : d);
    i = (fm1_ms - t[e]) / a;                    /* ms a click, this read */
    if (way[e] != up || i >= ACC_GAP)
        i = 127u;                               /* a new turn, or the other way */
    else if (range > 32 && ms[e] < ACC_GAP) {
        m = ACC_RATE / (i > ms[e] ? i : ms[e] ? ms[e] : 1u);
        a = range > 64 ? 8u : 4u;
        m = m < 1u ? 1u : m > a ? a : m;
    }
    t[e] = fm1_ms;
    ms[e] = i ? i : 1u;
    way[e] = (int8_t)up;
    return d * (int32_t)m;
}
static int set_param(uint32_t pid, int32_t v)   /* clamped to its range: 1 if it moved */
{
    int32_t lo = PINFO[pid][0], hi = pid == P_STEP ? PV(P_SLEN) - 1 : PINFO[pid][1];
    v = v < lo ? lo : v > hi ? hi : v;
    if (v == PV(pid)) return 0;
    set.p[pid] = (int16_t)v;
    return 1;
}
/* SELECT: the hand on the reel. The idea is GHOULBOX's (jasonpersinger's FM-1 dungeon synth, after Felucca: SELECT
 * as a hurdy-gurdy's crank, how fast it turns from when its clicks come). Here it is the tape: turned clockwise it
 * pushes the tape on (faster, higher), the other way it holds it back (slower, lower, darker, quieter), the more the
 * faster it turns, up to 2 semitones at 30 clicks a second; let go, the motor brings it back. A flick of the wrist
 * (as GHOULBOX's stroke: 1.7 x the recent speed on a reel already turning) and the tape catches: a dip and a tug */
#define REEL_STOP 300u                          /* ms without a click: let go */
static int32_t reel_v, reel_avg;                /* clicks a second x 16 (signed: clockwise +), now and of late */
static uint32_t reel_last, reel_flick_t;
static void reel_turn(int32_t d)                /* d clicks, now */
{
    uint32_t dt = fm1_ms - reel_last;
    int32_t v = dt > REEL_STOP ? 0 : d * 16000 / (int32_t)(dt ? dt : 1u), a = v < 0 ? -v : v;
    int32_t b = reel_avg < 0 ? -reel_avg : reel_avg;
    reel_last = fm1_ms;                         /* (from a stop: no speed yet; the next click has one) */
    if (!reel_avg)
        reel_avg = v;
    else {
        if (a * 10 > b * 17 && b >= 6 * 16 && (v ^ reel_avg) >= 0 && fm1_ms - reel_flick_t >= 70u) {
            p_flick_dir = (int8_t)(v < 0 ? -1 : 1);
            p_flick++;
            reel_flick_t = fm1_ms;
        }
        reel_avg += (v - reel_avg) * (int32_t)(dt < 128u ? dt : 128u) / 128;
    }
    reel_v = v;
}
static void reel_idle(void)                     /* between clicks: no faster than one over the time since; then let go */
{
    uint32_t e = fm1_ms - reel_last;
    int32_t m = e ? 16000 / (int32_t)e : 1 << 30, p;
    if (e > REEL_STOP)
        reel_v = reel_avg = 0;
    else
        reel_v = reel_v > m ? m : reel_v < -m ? -m : reel_v;
    p = reel_v * 20 / 3;                        /* 30 clicks a second: 2 semitones */
    p_reel16 = p > 3200 ? 3200 : p < -3200 ? -3200 : p;
}

static void go_group(uint32_t g)                /* a section's button: its page, or (in it) its next page */
{
    if (g != G_SEQ && seq_rec && !seq_play) {   /* step recording stays on SEQ's page: leaving it, REC goes off (else
                                                 * SELECT, a rest there, would never reach LAYER) */
        seq_rec = 0;
        chord_open = 0;
    }
    if (PG_GROUP[page] == g)
        page = G_FIRST[g] + (page - G_FIRST[g] + 1u) % G_COUNT[g];
    else
        page = g_last[g] ? g_last[g] : G_FIRST[g];
    g_last[g] = (uint8_t)page;
    touched = 99;
    redraw |= 0xFu;
}

static uint32_t prev_keys;
static uint8_t held_note[27], midi_note[128];
static uint32_t midi_och(void)                  /* the keys out on MIDI's CHANNEL (OMNI: 1) */
{
    return PV(P_MCH) ? (uint32_t)PV(P_MCH) - 1u : 0u;
}

static int16_t play_ok(uint32_t k, int32_t v)  /* a stored PLAY value, or its default if out of range */
{
    return (int16_t)(v >= PINFO[P_TONE + k][0] && v <= PINFO[P_TONE + k][1] ? v : PINFO[P_TONE + k][2]);
}
static int32_t old_set(uint32_t ver, uint32_t k)   /* a sound stored by settings 13 .. 15 -> now (-1: the SAX, gone) */
{
    uint32_t sax = ver == 15u ? 4u : 5u;        /* (15: E SAX, F PIANO; 13, 14: E PIANO, F SAX) */
    return k == sax ? -1 : (int32_t)(k > sax ? k - 1u : k);
}
static uint32_t new_set(uint32_t ver, uint32_t st)   /* where settings 13 .. 15 stored sound st's PLAY */
{
    return ver == 15u && st >= 4u ? st + 1u : st;
}
static void app_init(void)
{
    uint32_t k, n = 0;
    static mel_set15_t s;                       /* (the biggest: every version loads into its start) */
    mel_set_t *u = (mel_set_t *)(void *)&s;
    mel_set12_t *r = (mel_set12_t *)(void *)&s;
    mel_set10_t *q = (mel_set10_t *)(void *)&s;
    mel_set6_t *o = (mel_set6_t *)(void *)&s;
    const int16_t *p = 0;
    const uint8_t *st = 0;
    const int16_t (*pl)[NPLAY] = 0;
    uint32_t npl = MEL_NSETS;                   /* the sounds whose PLAY was stored */
    for (k = 0; k < NP; k++)
        set.p[k] = PINFO[k][2];
    set.ver = SET_VER;
    set.np = NP;
    if (!settings_load(u, sizeof *u) && u->ver == SET_VER && u->np == NP) {   /* (else: the defaults) */
        n = NP; p = u->p; st = &u->steps[0][0]; pl = u->play;
    } else if (!settings_load(&s, sizeof s) && s.ver >= 13u && s.ver <= 15u && s.np == NP) {
        n = NP; p = s.p; st = &s.steps[0][0]; pl = s.play; npl = NSETS15;
    } else if (!settings_load(r, sizeof *r) && (r->ver == 11u || r->ver == 12u || r->ver == 16u) && r->np == NP) {
        n = NP; p = r->p; st = &r->steps[0][0]; pl = r->play; npl = NSETS12;
    } else if (!settings_load(q, sizeof *q) && q->ver >= 7u && q->ver <= 10u && q->np == NP - 1u) {
        n = NP - 1u; p = q->p; st = &q->steps[0][0]; pl = q->play; npl = NSETS12;
    } else if (!settings_load(o, sizeof *o) && o->ver == 6u && o->np == NP - 2u) {
        n = NP - 2u; p = o->p; st = &o->steps[0][0];
    }
    if (n) {
        set.half = s.half == 1u;
        for (k = 0; k < n; k++)
            if (p[k] >= PINFO[k][0] && p[k] <= PINFO[k][1])
                set.p[k] = p[k];
        if (s.ver >= 13u && s.ver <= 15u) {     /* (six sounds: the SAX's place out; the SAX itself: A, no layer) */
            int32_t a = p[P_SOUND] >= 0 && p[P_SOUND] < (int32_t)NSETS15 ? old_set(s.ver, (uint32_t)p[P_SOUND]) : -1;
            int32_t b = p[P_BSND] > 0 && p[P_BSND] <= (int32_t)NSETS15 ? old_set(s.ver, (uint32_t)p[P_BSND] - 1u) : -1;
            set.p[P_SOUND] = (int16_t)(a < 0 ? 0 : a);   /* (stored as they were: out of today's range, not checked above) */
            set.p[P_BSND] = (int16_t)(b + 1);
        }
        for (k = 0; k < 64u; k++)
            set.steps[k / 4u][k % 4u] = st[k] & 127u ? st[k] : 0u;   /* (bit 7: a tie, from 16 on) */
    }
    for (k = 0; k < MEL_NSETS * NPLAY; k++) {   /* every sound's PLAY: its own, or (new) as PLAY was; the piano's
                                                 * from its own (before 8 it had the tapes'; E in every version: not
                                                 * MEL_SET_STRUCK, which has the vibraphone too since 16) */
        uint32_t st = k / NPLAY, i = k % NPLAY, os = n && s.ver >= 13u && s.ver <= 15u ? new_set(s.ver, st) : st;   /* (where it was stored) */
        if (n && s.ver < 17u && st >= NSETS12) {   /* (a sound newer than the settings, the VIOLINS: its own) */
            set.play[st][i] = (int16_t)MEL_SET_PLAY[st][i];
            continue;
        }
        set.play[st][i] = pl && os < npl && (s.ver >= 10u || st != SET_PIANO) ? play_ok(i, pl[os][i])
                        : n && st != SET_PIANO ? set.p[P_TONE + i] : (int16_t)MEL_SET_PLAY[st][i];
    }
    if (PV(P_PMODE) || !n)                      /* (OWN: the knobs are the sound playing's) */
        for (k = 0; k < NPLAY; k++)
            set.p[P_TONE + k] = set.play[PV(P_SOUND)][k];
    if (n && s.ver < 12u)                       /* (the old EQ's LOW was where SPEAKER is: FLAT) */
        set.p[P_SPK] = set.p[P_MCH] = set.p[P_SLOT] = 0;
    if (n && s.ver < 14u)                       /* (VELOCITY: new) */
        set.p[P_VEL] = PINFO[P_VEL][2];
    set.p[P_STEP] = 0;
    set.p[P_TUNE] = 0;                          /* (TUNE is gone from SETUP: none left from before) */
    for (k = 0; k < NPRE; k++) {                /* the presets (another version's, or not MEL's: an empty slot) */
        uint32_t i;
        if (blob_load(k, &pre[k], sizeof pre[k]) || pre[k].tag != PRE_TAG || pre[k].ver != PRE_VER) {
            pre[k].tag = 0;
            continue;
        }
        pre[k].half = pre[k].half == 1u;
        pre[k].by_lofi = pre[k].by_lofi == 1u;
        pre[k].by_fx = pre[k].by_fx == 1u;
        for (i = 0; i < NPREP; i++)
            if (pre[k].p[i] < PINFO[i][0] || pre[k].p[i] > PINFO[i][1])
                pre[k].p[i] = PINFO[i][2];
    }
    apply();
    for (k = 0; k < 27u; k++)
        held_note[k] = 255;
#if MEL_XLEN
    mel_x_check();
#endif
#if BOARD_SMK37
    smk_init();
#endif
    clk_last = fm1_ms;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    say("v" APP_VER);
}

static void play_keep(void)                     /* OWN: the PLAY knobs to the sound playing's */
{
    uint32_t k;
    if (PV(P_PMODE))
        for (k = 0; k < NPLAY; k++)
            set.play[PV(P_SOUND)][k] = set.p[P_TONE + k];
}
static void play_take(void)                     /* OWN: the sound playing's to the PLAY knobs */
{
    uint32_t k;
    if (PV(P_PMODE))
        for (k = 0; k < NPLAY; k++)
            set.p[P_TONE + k] = set.play[PV(P_SOUND)][k];
}
static void to_sound(int32_t v)                 /* the sound v (A = 0), with its PLAY */
{
    char s[24] = {0, ' ', ' ', 0};
    play_keep();
    set.p[P_SOUND] = (int16_t)v;
    play_take();
    changed(99);
    redraw |= 8u;
    s[0] = (char)('A' + PV(P_SOUND));
    put(s + 3, MEL_SET_NAME[PV(P_SOUND)]);
    say(s);
}
static void pend(uint32_t btn, uint32_t t0, uint32_t fired, uint32_t len, const char *what)   /* held a moment
                                                 * (not a tap), and what holding it does not done yet: the header says it */
{
    if (!fired && fm1_in.buttons & (1u << btn) && fm1_ms - t0 >= 150u) {
        pend_what = what;
        pend_t0 = t0;
        pend_len = len;
    }
}
/* PATTERN CLEARED can be undone: the same hold again within UNDO_MS, while what it left is untouched */
#define UNDO_MS 5000u
static uint8_t pat_undo[16][4];
static uint32_t t_pat_undo, cur_undo;
static int pat_undoable(void)
{
    uint32_t k;
    for (k = 0; k < 64u; k++)
        if (set.steps[k / 4u][k % 4u]) return 0;
    return t_pat_undo && fm1_ms - t_pat_undo < UNDO_MS;
}
static void octave(int32_t d)
{
    char s[16];
    if (!set_param(P_OCT, PV(P_OCT) + d)) return;
    changed(99);
    put_int(put(s, "OCTAVE "), PV(P_OCT), 1);
    say(s);
}
static void pedal_set(int on)                   /* the pedal holds what sounds, and what is let go while it is down */
{
    uint32_t k;
    pedal = (uint8_t)(on != 0);
    if (pedal) {
        for (k = 0; k < 128u; k++)
            if (in_get(k)) in_set(k, S_PED, 0);
    } else
        in_clear(S_PED);
}
static void hold_switch(void)                   /* HOLD on: what the keys (and MIDI) hold now stays too; off: all goes */
{
    uint32_t k;
    hold = !hold;
    if (hold) {
        for (k = 0; k < 128u; k++)
            if (in_get(k) & (S_KEY | S_MIDI)) in_set(k, S_LATCH, 0);
    } else
        in_clear(S_LATCH);
    say(hold ? "HOLD ON" : "HOLD OFF");
}
#if BOARD_SMK37
#include "mel_smk.h"
#endif
static void pre_say(const char *what, uint32_t k) /* "LOADED 3" */
{
    char s[24];
    put_int(put(s, what), (int32_t)k + 1, 0);
    say(s);
}
static void pre_load(uint32_t k)
{
    uint32_t i;
    if (!pre[k].tag) { pre_say("EMPTY ", k); return; }
    play_keep();                                /* (OWN: the sound left keeps its PLAY; the one loaded gets the preset's) */
    for (i = 0; i < NPREP; i++)
        set.p[i] = pre[k].p[i];
    play_keep();
    set.half = pre[k].half;
    by_lofi = pre[k].by_lofi;
    by_fx = pre[k].by_fx;
#if BOARD_SMK37
    undo_pid = -1;                              /* (UNDO: one knob's change; not of a sound that is gone) */
#endif
    changed(99);
    redraw |= 0xFu;
    pre_say("LOADED ", k);
}
static void pre_save(uint32_t k)                /* kept now; to the flash when silent (app_loop) */
{
    pre_now(&pre[k]);
    pre_dirty |= (uint8_t)(1u << k);
    redraw |= 11u;
    if (!quiet()) say("SAVES WHEN SILENT");
}
static void buttons(void)
{
    uint32_t rel, b = fm1_input_edges(&rel);    /* pressed / released since the last call */
    static uint32_t t_rec, rec_long, t_fx, fx_long, t_lfo, lfo_long, t_env, env_long, t_save, save_long, save_from, t_sel, sel_long = 1;
    static char save_what[16], load_what[16];
    const char *was = pend_what;
    pend_what = 0;
#if BOARD_SMK37
    smk_buttons(b);
#endif
    if (b & (1u << BTN_OCT_DOWN)) octave(-1);
    if (b & (1u << BTN_OCT_UP)) octave(1);
    {                                           /* OCT- and OCT+ held 5 s: the USB rescue (the update mode the SMK-37's
                                                 * other firmwares open the same way), as if it had failed to start */
        static uint32_t t_both;
        uint32_t both = (1u << BTN_OCT_DOWN) | (1u << BTN_OCT_UP);
        if ((fm1_in.buttons & both) != both) t_both = 0;
        else if (!t_both) t_both = fm1_ms ? fm1_ms : 1u;
        else if (fm1_ms - t_both >= 5000u) {
#if !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
            bootguard.failed = 1u;              /* (bootguard_begin: a second failed start -> the rescue) */
            bootguard.pending = 1u;
            fm1_reboot();
#endif
            t_both = 0;
        }
    }
    if (b & (1u << BTN_HOME)) {                 /* HOME: to PLAY; there, the next sound */
        if (PG_GROUP[page] == G_PLAY) to_sound((PV(P_SOUND) + 1) % (int32_t)MEL_NSETS);   /* (round and round) */
        else go_group(G_PLAY);
    }
    /* LFO and FX: a press turns to the section (or its next page) when let go; held 0.6 s, its bypass instead */
    if (b & (1u << BTN_LFO)) { t_lfo = fm1_ms; lfo_long = 0; }
    if (fm1_in.buttons & (1u << BTN_LFO) && !lfo_long && fm1_ms - t_lfo > 600u) {
        lfo_long = 1;
        by_lofi = !by_lofi;
        apply();
        say(by_lofi ? "LOFI OUT" : "LOFI IN");
        redraw |= 3u;
    }
    if (rel & (1u << BTN_LFO) && !lfo_long) go_group(G_LOFI);
    if (b & (1u << BTN_FX)) { t_fx = fm1_ms; fx_long = 0; }
    if (fm1_in.buttons & (1u << BTN_FX) && !fx_long && fm1_ms - t_fx > 600u) {
        fx_long = 1;
        by_fx = !by_fx;
        apply();
        say(by_fx ? "FX OUT" : "FX IN");
        redraw |= 3u;
    }
    if (rel & (1u << BTN_FX) && !fx_long) go_group(G_FX);
    if (b & (1u << BTN_GLO)) go_group(G_SETUP);
    if (b & (1u << BTN_SEQ)) go_group(G_SEQ);
    if (b & (1u << BTN_ARP)) {                  /* to the ARP page; there, ARP on / off */
        if (page == PG_ARP || !arp_on) {
            arp_enable(!arp_on);
            say(arp_on ? "ARP ON" : "ARP OFF");
        }
        go_group(G_ARP);
    }
    if (b & (1u << BTN_PLAY))
        seq_start(!seq_play);
    if (b & (1u << BTN_REC)) { t_rec = fm1_ms; rec_long = 0; }   /* REC: recording on / off when let go; held, the
                                                 * pattern cleared */
    if (rel & (1u << BTN_REC) && !rec_long) {
        seq_rec = !seq_rec;
        chord_open = 0;
        memset(rec_st, 255, sizeof rec_st);     /* (a key held from before REC: not tied on) */
        if (page != PG_SEQ) go_group(G_SEQ);
        say(seq_rec ? (seq_play ? "REC" : "STEP REC") : "REC OFF");
        redraw |= 0xFu;
    }
    if (b & (1u << BTN_SEL)) {
        if (seq_rec && !seq_play && page == PG_SEQ) {   /* step recording: a rest; with keys held, a tie */
            uint32_t k;
            for (k = 0; k < 128u && !(in_get(k) & (S_KEY | S_MIDI)); k++)
                ;
            if (k < 128u)
                rec_tie_step();
            else {
                for (k = 0; k < 4u; k++) set.steps[seq_cur][k] = 0;
                seq_cur = (seq_cur + 1u) % (uint32_t)PV(P_SLEN);
                chord_open = 0;
            }
            changed(99);
            redraw |= 8u;
        } else if (seq_rec && seq_play && page == PG_SEQ) {   /* REC while playing: held, the steps it passes erased */
            step_erase(seq_step);
            seq_release();
        } else if (page == PG_PRE)              /* on PRESETS: the slot's sound */
        {                                       /* (held: a tap by mistake would lose the sound being made) */
            if (pre[PV(P_SLOT)].tag) { t_sel = fm1_ms; sel_long = 0; }
            else pre_say("EMPTY ", (uint32_t)PV(P_SLOT));
        } else if (page == PG_LAYER) {            /* on LAYER: the next SOUND, OFF A B C D E */
            set.p[P_BSND] = (int16_t)((PV(P_BSND) + 1) % ((int32_t)MEL_NSETS + 1));
            changed(0);
        } else
            go_group(G_LAYER);
    }
    if (fm1_in.buttons & (1u << BTN_REC) && !rec_long && fm1_ms - t_rec > 1000u) {
        uint32_t k, had = 0;
        rec_long = 1;
        if (pat_undoable()) {                   /* (again, soon: as it was) */
            for (k = 0; k < 64u; k++)
                set.steps[k / 4u][k % 4u] = pat_undo[k / 4u][k % 4u];
            seq_cur = cur_undo;
            t_pat_undo = 0;
            say("PATTERN BACK");
        } else {
            for (k = 0; k < 64u; k++) {
                had |= pat_undo[k / 4u][k % 4u] = set.steps[k / 4u][k % 4u];
                set.steps[k / 4u][k % 4u] = 0;
            }
            cur_undo = seq_cur;
            seq_cur = 0;
            t_pat_undo = had ? (fm1_ms ? fm1_ms : 1u) : 0u;
            say("PATTERN CLEARED");
        }
        changed(99);
        redraw |= 8u;
    }
    if (b & (1u << BTN_ENV)) { t_env = fm1_ms; env_long = 0; }   /* ENV: HOLD when let go; held, HALF SPEED on / off */
    if (fm1_in.buttons & (1u << BTN_ENV) && !env_long && fm1_ms - t_env > 600u) {
        env_long = 1;
        set.half = !set.half;
        changed(99);
        say(set.half ? "HALF SPEED" : "FULL SPEED");
        redraw |= 3u;
    }
    if (rel & (1u << BTN_ENV) && !env_long)
        hold_switch();
    if (b & (1u << BTN_SAVE)) {                 /* SAVE: to PRESETS; there, held: the sound into the slot, a tap: back */
        t_save = fm1_ms;
        save_long = page != PG_PRE;             /* (the press that opens the page does no more) */
        if (save_long) {
            save_from = page;
            go_group(G_PRE);
        }
    }
    if (fm1_in.buttons & (1u << BTN_SAVE) && !save_long && fm1_ms - t_save > 600u) {
        save_long = 1;
        pre_save((uint32_t)PV(P_SLOT));
    }
    if (page != PG_PRE || !(fm1_in.buttons & (1u << BTN_SEL))) sel_long = 1;   /* (let go before: nothing) */
    if (!sel_long && fm1_ms - t_sel > 600u) {
        sel_long = 1;
        pre_load((uint32_t)PV(P_SLOT));
    }
    if (rel & (1u << BTN_SAVE) && !save_long && page == PG_PRE) {
        page = save_from;
        touched = 99;
        redraw |= 0xFu;
    }
    pend(BTN_LFO, t_lfo, lfo_long, 600u, by_lofi ? "LOFI IN" : "LOFI OUT");
    pend(BTN_FX, t_fx, fx_long, 600u, by_fx ? "FX IN" : "FX OUT");
    pend(BTN_ENV, t_env, env_long, 600u, set.half ? "FULL SPEED" : "HALF SPEED");
    put_int(put(save_what, pre[PV(P_SLOT)].tag ? "REPLACE " : "SAVE "), PV(P_SLOT) + 1, 0);
    put_int(put(load_what, "LOAD "), PV(P_SLOT) + 1, 0);
    pend(BTN_SEL, t_sel, sel_long, 600u, load_what);
    pend(BTN_SAVE, t_save, save_long, 600u, save_what);
    pend(BTN_REC, t_rec, rec_long, 1000u, pat_undoable() ? "PATTERN BACK" : "CLEAR PATTERN");
    if (pend_what != was) redraw |= 1u;
}

static void knobs(void)
{
    uint32_t k;
    int32_t d;
#if BOARD_SMK37
    {                                           /* K1 TONE, K4 PITCH (the pads choose the sound) */
        static const uint8_t PID[2] = {P_TONE, P_PITCH}, ENC[2] = {ENC_MASTER, ENC_PRESETS};
        for (k = 0; k < 2u; k++) {
            int32_t old = PV(PID[k]);
            if ((d = turn(ENC[k], PINFO[PID[k]][1] - PINFO[PID[k]][0])) != 0 && set_param(PID[k], old + d * PINFO[PID[k]][3])) {
                char s[24], *p = put(s, k ? "PITCH " : "TONE ");
                UNDO_NOTE(PID[k], old);
                changed(PG_GROUP[page] == G_PLAY ? k : 99u);
                fmt_val(&CTL[PG_PLAY][k], PV(PID[k]), p);
                say(s);
            }
        }
    }
#else
    if ((d = turn(ENC_PRESETS, 0)) != 0) {         /* the sound, on every page: A .. F, and there it stops */
        int32_t v = PV(P_SOUND) + d, hi = (int32_t)MEL_NSETS - 1;
        v = v < 0 ? 0 : v > hi ? hi : v;
        if (v != PV(P_SOUND)) to_sound(v);
    }
#endif
    if ((d = fm1_enc_take(ENC_SELECT)) != 0)    /* SELECT: the hand on the reel (the pages: the sections' buttons) */
        reel_turn(d);
    reel_idle();
    if ((d = turn(ENC_ALGORITHM, PINFO[P_BPM][1] - PINFO[P_BPM][0])) != 0 && set_param(P_BPM, PV(P_BPM) + d)) {   /* ALGORITHM: the tempo, anywhere */
        UNDO_NOTE(P_BPM, PV(P_BPM) - d);
        changed(99);
        {
            char s[16];
            put(put_int(put(s, "TEMPO "), PV(P_BPM), 0), " BPM");
            say(s);
        }
    }
    set.p[P_STEP] = (int16_t)seq_cur;
    for (k = 0; k < 4u; k++) {                  /* KNOB 1..4: this page's */
        const ctl_t *c = &CTL[page][k];
        int32_t range = c->fmt == F_ENUM || c->fmt == F_SND || c->pid == P_STEP ? 0 : PINFO[c->pid][1] - PINFO[c->pid][0];
        if ((d = turn(ENC_KNOB1 + k, range)) != 0 && c->pid == P_PMODE && c->name) {   /* SOUNDS: OWN keeps, then takes */
            play_keep();
            if (set_param(P_PMODE, PV(P_PMODE) + d)) {
                play_take();
                changed(k);
            }
            continue;
        }
        if (d && c->name && c->pid != P_STEP && c->pid != P_SLOT) UNDO_NOTE(c->pid, PV(c->pid));
        if (d && c->name && set_param(c->pid, PV(c->pid) + d * PINFO[c->pid][3])) {
            if (c->pid == P_STEP) { seq_cur = (uint32_t)PV(P_STEP); chord_open = 0; touched = k; redraw |= 10u; continue; }
            if (c->pid == P_SLOT) { touched = k; t_change = fm1_ms; redraw |= 10u; continue; }   /* (only looking: nothing to save) */
            if (c->pid == P_SLEN) {
                if (seq_cur >= (uint32_t)PV(P_SLEN)) seq_cur = 0;
                if (seq_step >= (uint32_t)PV(P_SLEN)) seq_step = 0;
            }
            if (c->pid == P_LEN) redraw |= 4u;
            if (c->pid == P_COLOR) redraw |= 0xFu;
            changed(k);
        }
    }
}

static void app_loop(void)
{
    static uint32_t t_tapes, t_stage, t_head, head_lv;
    uint32_t keys, down, up, k, base, lit = 0, sum = 0;
    uint8_t st, d1, d2;

    base = (uint32_t)((int32_t)KEY0 + 12 * PV(P_OCT) + PV(P_PITCH));
    keys = fm1_in.notes;                        /* bit k: key k (0 = F3 .. 26 = G5) */
    down = keys & ~prev_keys;
    up = prev_keys & ~keys;
    if (down && hold && !(prev_keys & ~up))     /* HOLD: the first key of a new chord lets the last one go */
        in_clear(S_LATCH);
    for (k = 0; k < 27u; k++) {                 /* (a key stops the note it started: octave and pitch may change meanwhile) */
        if (down >> k & 1u) {
            held_note[k] = (uint8_t)(base + k);
#if BOARD_SMK37
            smk_note_vel[held_note[k]] = smk_vel_last = KEY_VEL(k);
#endif
            in_set(held_note[k], S_KEY | (hold ? S_LATCH : 0u), 0);
            rec_note(held_note[k]);
            midi_send(0x90u | midi_och(), held_note[k], KEY_VEL(k));
        }
        if (up >> k & 1u && held_note[k] < 128u) {
            in_set(held_note[k], pedal ? S_PED : 0u, S_KEY);
            midi_send(0x80u | midi_och(), held_note[k], 0);
            held_note[k] = 255;
        }
    }
    prev_keys = keys;
#if BOARD_SMK37
    smk_poll(base);                             /* the outer keys, the pads, the faders, the wheels, the pedal */
#endif

    buttons();
    knobs();

    while (midi_get(&st, &d1, &d2)) {           /* USB-MIDI and TRS in, on SETUP > MIDI's CHANNEL (OMNI: any); PITCH
                                                 * moves it as it moves the keys */
        uint32_t ty = st & 0xF0u;
        if (ty >= 0x80u && ty < 0xF0u) {        /* (a channel's: the MIDI page shows where it came) */
            midi_ch_t[st & 15u] = fm1_ms ? fm1_ms : 1u;
            if (PV(P_MCH) && (st & 15u) != (uint32_t)PV(P_MCH) - 1u)
                continue;
        }
        d1 &= 127u;
        if (ty == 0x90u && d2) {
            int32_t nt = (int32_t)d1 + PV(P_PITCH);
            midi_note[d1] = (uint8_t)(nt < 0 ? 0 : nt > 127 ? 127 : nt);
#if BOARD_SMK37
            smk_note_vel[midi_note[d1]] = d2 & 127u;
#endif
            in_set(midi_note[d1], S_MIDI | (hold ? S_LATCH : 0u), 0);
            rec_note(midi_note[d1]);
        } else if (ty == 0x80u || ty == 0x90u)
            in_set(midi_note[d1], pedal && in_get(midi_note[d1]) ? S_PED : 0u, S_MIDI);
        else if (ty == 0xB0u && d1 == 64u)      /* the sustain pedal */
            pedal_set(d2 >= 64u);
        else if (ty == 0xB0u && d1 == 1u)
            p_mod = d2;
        else if (ty == 0xB0u && (d1 == 120u || d1 == 123u))
            in_clear(S_MIDI | S_PED | S_LATCH);
        else if (ty == 0xE0u)
            p_bend16 = (((int32_t)d2 << 7 | d1) - 8192) * 25 / 64;   /* +-2 semitones, 1/16 cents */
    }
    if (!keys) {                                /* step recording: every key up ends the chord */
        for (k = 0; k < 128u && !(in_get(k) & (S_KEY | S_MIDI)); k++)
            ;
        if (k == 128u) rec_all_up();
    }
    clock_run();

    /* what sounds, on the keys of this octave */
    base = (uint32_t)((int32_t)KEY0 + 12 * PV(P_OCT) + PV(P_PITCH));
    for (k = 0; k < NV; k++) {
        if (voice[k].busy && voice[k].amp && voice[k].note >= base && voice[k].note < base + 27u)
            lit |= 1u << (voice[k].note - base);
        if (voice[k].busy) sum += (uint32_t)voice[k].amp >> 16;   /* 256 a voice */
    }
    for (k = 0; k < 27u; k++)
        fm1_led_key(KEY_LED(k), lit >> k & 1u);
    fm1_led_key(BTN_OCT_DOWN, PV(P_OCT) < 0);
    fm1_led_key(BTN_OCT_UP, PV(P_OCT) > 0);
    fm1_led_key(BTN_PLAY, seq_play && (seq_tick < 12u));   /* PLAY blinks in time */
    fm1_led_key(BTN_REC, seq_rec);
    fm1_led_key(BTN_ARP, arp_on);
    fm1_led_key(BTN_ENV, hold);
    fm1_led_key(BTN_HOME, PG_GROUP[page] == G_PLAY);       /* the section you are in */
    fm1_led_key(BTN_LFO, PG_GROUP[page] == G_LOFI ? (fm1_ms >> 8) & 1u : !by_lofi);   /* lit: in, dark: out, */
    fm1_led_key(BTN_FX, PG_GROUP[page] == G_FX ? (fm1_ms >> 8) & 1u : !by_fx);           /* blinking: its section */
    fm1_led_key(BTN_EDIT, 0);                   /* (EDIT: free, for later) */
    fm1_led_key(BTN_GLO, PG_GROUP[page] == G_SETUP);
    fm1_led_key(BTN_SEQ, PG_GROUP[page] == G_SEQ);
    fm1_led_key(BTN_SAVE, page == PG_PRE);
    fm1_led_key(BTN_SEL, PV(P_BSND) != 0 || page == PG_LAYER);   /* lit: a layer sounds (or its page is up) */
#if BOARD_SMK37
    smk_leds();
#endif

    ui_lv += ((int32_t)(sum > 256u ? 256u : sum) - ui_lv) / 4;
    if (!sum && ui_lv < 4) ui_lv = 0;           /* (the division alone would leave it at 1..3: never still) */
    if (touched < 99u && fm1_ms - t_change > 1500u) {   /* the knob's light goes out */
        touched = 99;
        redraw |= 8u;
    }
    batt_poll();
    if (t_msg && fm1_ms - t_msg > 1400u) {
        t_msg = 0;
        redraw |= 1u;
    }
#if BOARD_SMK37
    if (smk_check())                            /* KNOB BANK held at power-on: the panel check instead */
        goto smk_drawn;
#endif
    if ((redraw & 1u) || ((ui_lv || reel16) && fm1_ms - t_head >= 100u) || (!ui_lv && head_lv)
        || (pend_what && fm1_ms - t_head >= 40u)) {     /* (a hold's bar fills) */
        draw_header(ui_lv > 0);                 /* (the reel turns while something sounds) */
        t_head = fm1_ms;
        head_lv = (uint32_t)ui_lv;
    }
    ui_motion();
    if ((redraw & 2u) || (stage_moves() && fm1_ms - t_stage >= 50u)) {
        draw_stage();                           /* (~20 fps while something moves) */
        t_stage = fm1_ms;
    }
    if (redraw & 8u) draw_plate();
    if ((redraw & 4u) || fm1_ms - t_tapes >= 40u) {
        draw_tapes(base, (redraw & 4u) != 0);
        t_tapes = fm1_ms;
    }
#if BOARD_SMK37
smk_drawn:
#endif
    redraw = 0;

    if (dirty && fm1_ms - t_change > 2000u && quiet()) {
        play_keep();
        settings_save(&set, sizeof set);        /* only when silent: an erase stalls the sound */
        dirty = 0;
    }
    if (pre_dirty && quiet()) {                 /* a preset saved, one a turn (as the settings: when silent) */
        for (k = 0; !(pre_dirty >> k & 1u); k++)
            ;
        pre_dirty &= (uint8_t)~(1u << k);
        pre_say(blob_save(k, &pre[k], sizeof pre[k]) ? "NOT SAVED " : "SAVED ", k);
    }
}

#ifndef DINGHY_WEB
static void app_main(void)
{
    app_init();
    for (;;) {
        platform_poll();
        app_loop();
    }
}
#endif
