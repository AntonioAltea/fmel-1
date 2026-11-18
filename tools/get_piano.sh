#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# MEL's piano: the Salamander Grand Piano V3 (a Yamaha C5, Alexander Holm, CC BY 3.0: LICENSING.md) as genkigenki's
# Erik37 cut it into its bank (app/assets/erik37.bank, MPL-2.0 engine) and as its engine plays it: six keys, C3..E5
# five or six semitones apart, struck at velocity 80 and held 1.3 s (tools/erk_render.c). Only to make firmware/gen/mel_tapes.h
# again (tools/gen_tapes.py): the build takes that, in the tree. Needs a C compiler; ~0.5 MB.
#   tools/get_piano.sh          ->  tapes/erik37/ (its bank and engine), tapes/wav/Piano/{C3,F#3,B3,F4,A#4,E5}.wav
set -e
cd "$(dirname "$0")/.."
ERIK=649aa27c41abdf0be5280e268861fdf6e0ff8154    # (the commit they are taken from: Erik37 1.3)
BASE="https://raw.githubusercontent.com/genkigenki/erik37/$ERIK/app"
mkdir -p tapes/erik37 tapes/wav/Piano
for p in assets/erik37.bank dsp/erk.c dsp/erk.h dsp/erk_bank.h dsp/erk_codec.h dsp/erk_pad.h; do
    [ -s "tapes/erik37/${p#*/}" ] || curl -sSLf --retry 3 -o "tapes/erik37/${p#*/}" "$BASE/$p"
done
cc -O2 -w -Itapes/erik37 -o tapes/erik37/erk_render tools/erk_render.c tapes/erik37/erk.c -lm
rm -f tapes/wav/Piano/*.wav                     # (only these keys: gen_tapes.py takes every file there)
for e in "48 C3" "54 F#3" "59 B3" "65 F4" "70 A#4" "76 E5"; do
    set -- $e
    tapes/erik37/erk_render tapes/erik37/erik37.bank "$1" 80 1.3 "tapes/wav/Piano/$2.wav"
done
echo "piano: $(ls tapes/wav/Piano | wc -l | tr -d ' ') WAV"
