# FMEL-1

<p><img src="web/emu/img/choir.png" width="240" alt="The choir tape"> <img src="web/emu/img/tape.png" width="240" alt="The LOFI page: the cassette"></p>

This is a personal project to create a few sounds I'm interested in for the M-VAVE FM-1 and SMK-37.

## What is this?
This firmware, based on [zvenson's dinghy](https://github.com/zvenson/dinghy), aims to reproduce Mellotron sounds and
color them with some basic FX and lo-fi tape effects. It also lets you mix two different Mellotron sounds together.

**[Try it in your browser](https://antonioaltea.github.io/fmel-1/)**: the same code the keyboard runs, in a simulator
(FM-1 or SMK-37). To install it, use the [web installer](https://antonioaltea.github.io/fmel-1/install/) (Chrome or
Edge; FM-1 or SMK-37) or download the newest [release](https://github.com/AntonioAltea/fmel-1/releases/latest).

It runs on the M-Vave FM-1 and the SMK-37 (Pro, Elite, MKE-P37). SMK-37 controls: [SMK37.md](SMK37.md).

## Sounds

A FLUTE, B CHOIR, C CELLO, D VIBES, F VIOLINS: Mellotron M400S tapes. E PIANO: the Salamander Grand (a Yamaha C5), as Erik37 plays it.

## Next (in develop, not released yet)

- PRESETS (the SAVE button; BT on the SMK-37): eight slots for your own sounds, two rows of four, each with its sound's drawing. KNOB 1 chooses the SLOT, SEL (SCALE) held 0.6 s loads it, SAVE held saves the sound there (over what it had); SAVE again goes back. The screen says which button does what. A preset keeps the sound, OCTAVE, PLAY, the LAYER, LOFI, FX, HALF SPEED and whether LOFI and FX are in; not SETUP, the tempo, ARP or SEQ. The settings still save themselves, so SAVE no longer does.
- F VIOLINS: the M400's three violins (Taijiguy's MkII Violins tape), 7 tapes of 1.65 s in 6-bit ADPCM (a blind duel against every other way of spending their 100 KB, the 4-bit choir's way too). On the FM-1 they live outside the app, in the flash Felucca and the other firmwares of the family keep their projects and samples in (0x97000): installing FMEL-1 on an FM-1 erases what another firmware saved there. On the SMK-37 they are inside the app, as the other sounds. Saved settings load; the violins start from their own PLAY.
- VIBES: struck anew at every press, like the piano. Played again under the sustain pedal or a long RELEASE, its notes came back quieter and quieter, without their attack (the tape went on where it had died away to).
- SETUP > MIDI (GLO a fourth time): CHANNEL, OMNI or 1-16. MIDI in listens only to that channel; the keys go out on it (OMNI: channel 1). The page lights the channels it hears and marks the ones messages arrive on. OMNI, as before, until you change it.
- PIANO: six keys of the Salamander Grand, rendered by genkigenki's Erik37 engine, in 6-bit ADPCM: no hiss under the notes. It is E now.
- Less hiss: the sound keeps 4 more bits from the voices to the DAC (through LOFI, ECHO, REVERB and the limiter). The hiss at the end of the notes, under LOFI with HISS at 0, and from the reverb is gone. USB audio stays 16-bit.
- FLUTE: 1.0's tapes, now through the same low-pass as the other tapes: the fizz above 5.5 kHz is gone (blind test: any low-pass won over none).
- VIBES: its tapes in 6-bit ADPCM instead of 4 (the same five tapes, without the 4-bit grain; blind test).
- LOFI and FX in and out: their fade now gets all the way (it stopped just short).
- VOLUME: moving it no longer rasps (it changed in steps every 5.8 ms; now it glides).
- More than 12 notes at once: the voice taken for the new note fades out in 3 ms instead of stopping dead (a click).
- USB audio: the quiet ends (tails, reverb) are dithered to 16 bit instead of cut, so they fade out cleanly.
- SAX: out, to make room for the piano. Saved settings follow: a saved SAX comes back as FLUTE, a SAX layer as none.
- SMK-37: pads 1-6 are the sounds, 9-14 their layers (6 and 14: the violins).
- SEQ: notes held over several steps (ties). Step recording: hold the key(s) and press SEL, once a step to add (SEL alone is still a rest). Recording while playing: a key held into the next steps ties on into them. A tied note is struck once and holds over GATE; on the screen, a line back to the step before. (An older FMEL-1 reads a tie as a rest.)
- EQ moved to SETUP: GLO's second page (SETUP, EQ, SOUNDS, MIDI). EDIT is free for now (EDIT held no longer sets the EQ FLAT).
- Knobs in a steadier order. REVERB: SIZE, TYPE, TONE, MIX (KNOB 3 is TONE and KNOB 4 is MIX on every FX page). SEQ: STEP, LENGTH, SWING, GATE (GATE last, as on ARP). LOFI: TAPE is the motor (WOW, FLUTTER, DRIFT, DROPOUT), WEAR the sound (DRIVE, AGE, HISS, CRUSH).
- ARP and SEQ show the tempo.
- SEQ: erase while it plays. With REC on, hold SEL: every step it passes is emptied. Stopped, as before: STEP to the step, SEL makes it a rest.

## New in 1.3

- Newer FM-1s with the UC25HQ80 flash chip (0xB36014) save settings and patterns to flash. Before, they kept them in RAM only, and lost them on power off. From Dinghy 0.5.

## New in 1.2

- FLUTE: 1.0's again: its 12 tapes in IMA ADPCM, each key its own level, no low-pass. With LOFI and FX out, it plays as 1.0 to the sample. (1.1's had a whoosh at the start of its low notes.)
- SAX: 8-bit PCM, now packed without loss: the same sound in 30 KB less.

## New in 1.1

- E SAX: Taijiguy's tenor sax tape. PIANO moves to F; saved settings follow it.
- PIANO: VCSL's samples played clean (was SLOOP's LOFI KEYS).
- SMK-37 support: 37 velocity keys, pads, faders, wheels, pedal.
- SETUP > VELOCITY (SMK-37): how far the softest note drops. 0%: 0 dB. 50%: -20 dB. 100%: -40 dB.
- Mod wheel (SMK-37, or MIDI CC 1): vibrato DEPTH, from the page's value to 100%, and its MIX to fully wet.
- OCT- and OCT+ held 5 s: restart into USB rescue mode.
- Tapes in block ADPCM (genkigenki's Erik37 format). Flute and sax in 8-bit PCM.
- Installer and simulator: FM-1 / SMK-37 selector.
- REC held 1 s clears the pattern (was SEL held, in step recording).
- SEQ steps play at full level (SMK-37); playing over them does not change it.
- AGE adds no hiss. HISS is the only hiss control.

## Disclaimer

This is a hobby project, not an official M-VAVE thing. Install at your own risk. If something goes wrong,
the installer's "If something goes wrong" section shows how to get back to the official firmware. Holding OCT- and
OCT+ for 5 s restarts the keyboard into USB rescue mode.

## The tapes

FMEL-1 plays real Mellotron tapes: the samples Bernie Kornowicz (Taijiguy) recorded from his 1973 Mellotron M400S,
serial #500, with new tapes and frames, and shared on his site [leisureland.us](https://web.archive.org/web/2023/http://leisureland.us/) (via the Wayback Machine).

They are his work, not mine, and not under this repository's GPL licence. His terms, in his own words
([KVR, 4 May 2021](https://www.kvraudio.com/forum/viewtopic.php?t=561309)): "they are free to use, but cannot be used
in any commercial, for profit software." FMEL-1 is free and not for profit, so it carries them: packed at 11025 Hz,
a few seconds of each, as block ADPCM in genkigenki's [Erik37](https://github.com/genkigenki/erik37) format (the flute
as IMA ADPCM) in `firmware/gen/mel_tapes.h`, and so inside every build (`mel*.fwsc`, the web version).

So: share FMEL-1 freely, but don't sell it, nor anything with these tapes in it. Thank you, Bernie.

The fifth sound, E PIANO, is not a Mellotron tape: it is the Salamander Grand Piano V3 (a Yamaha C5 recorded by
Alexander Holm, CC BY 3.0) as genkigenki's [Erik37](https://github.com/genkigenki/erik37) cut it into its bank and as
its engine plays it: six keys, C3 to E5, struck at velocity 80. FMEL-1 plays them clean: an octave up from the keys,
0.75 s of each at 22050 Hz in 6-bit block ADPCM (in 4 bits it hissed under the notes), each key's own decay going on as
it rings; about 77 KB.

The sixth, F VIOLINS, is his MkII Violins tape: 7 keys, 1.65 s of each in 6-bit block ADPCM, about 97 KB. The FM-1's app
has no room left for them, so there they are outside it, at flash 0x97000 (`MEL_XDATA`, section `.xzone`): the update
loader writes them with the app, and MEL plays them only if they are there as it was built (their head and CRC32),
else F is silent. That zone is where Felucca and the other firmwares of the family keep their projects and samples: an
FM-1 that gets FMEL-1 loses them. On the SMK-37 they are inside the app.

To pack the tapes again (another selection, other lengths), fetch his originals (from his old site, via the Wayback
Machine) and run the packer:

    tools/get_tapes.sh                                  # into tapes/, which git ignores
    tools/get_piano.sh                                  # the piano (Erik37's bank, rendered), also into tapes/
    tools/gen_tapes.py firmware/gen/mel_tapes.h

## Credits

- Drawings by my friend Javi
- [Dinghy](https://github.com/zvenson/dinghy) by zvenson: the firmware FMEL-1 grew out of
- genkigenki: the SMK-37 board layer ([fm1-to-smk37](https://github.com/genkigenki/fm1-to-smk37)), the first SMK-37
  build of FMEL-1, the tapes' block ADPCM ([Erik37](https://github.com/genkigenki/erik37))
- [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita (@kurogedelic), Hügelton Instruments: the FM-1
  platform underneath
- [SLOOP](https://github.com/isod89/sloop-fm1) by isod89: its changes to that platform
- [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) by Leo Kuroshita: the rescue, if an update goes
  wrong
- The Mellotron M400S tapes by Bernie Kornowicz (Taijiguy), from his site [leisureland.us](https://web.archive.org/web/2023/http://leisureland.us/) (via the Wayback Machine) (see above)
- The browser version follows the emulators of X0X, Felucca and FoMni
- The EQ: Felucca's SPEAKER EQ (FLAT, LOWCUT, BASS+), as it is there
- The reverbs: HALL after Felucca's, PLATE Jon Dattorro's after FoMni's (Charles Vestal)
- SELECT as the hand on the tape's reel: the idea is GHOULBOX's crank (jasonpersinger, [ghoulbox-fm1-dungeon-synth](https://github.com/jasonpersinger/ghoulbox-fm1-dungeon-synth))
- [Terminus](https://terminus-font.sourceforge.net) by Dimitar Zhekov: the screen's font (SIL OFL 1.1)
- [JieLi AC79 SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK): the boot files a build is packaged with
