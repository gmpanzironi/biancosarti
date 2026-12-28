[![BIANCOSARTI: an FM-1 on a zigzag floor, a white flower and a red curtain behind it](docs/img/cover.png)](https://gmpanzironi.github.io/biancosarti/)

# BIANCOSARTI

Eight classic keyboards for the M-VAVE FM-1. **[Play it in your browser](https://gmpanzironi.github.io/biancosarti/)**.

Conceived and developed by Gian Marco Panzironi, Rome 2026
([Instagram](https://www.instagram.com/gianmarcomelispanzironi/), [Bandcamp](https://biancosarti.bandcamp.com/)).

> **Status: not tested on a real FM-1 yet.** It runs in the simulator and in the browser. Testers are welcome: open an
> issue. Install a test build only if you know how to put another firmware back.

## Sounds

| Instrument | Source |
| --- | --- |
| Yamaha CP70 | recordings (of a CP80, its bigger sister) |
| Roland Juno-106 | recording: a chorused bass, sounding an octave down |
| Rhodes Mark I | recordings (1977) |
| Wurlitzer | recordings (EP200) |
| Hohner Pianet T | recordings |
| Hammond B-3 | modelled: tonewheels, percussion, vibrato, rotary speaker |
| Minimoog | modelled: three oscillators, ladder filter, glide, one note at a time |
| Prophet-5 | modelled: five voices, 4-pole filter |
| DREAMS | a set that plays itself: new wave, then Berlin techno (on the web page; not in a release yet) |

All go through the same effects: drive, tremolo or wah, chorus or phaser, digital or analog delay, reverb.

## Controls

| Control | What it does |
| --- | --- |
| PRESETS | the instrument |
| KNOB1-KNOB4 | drive, tremolo or wah, chorus or phaser, reverb; on the other pages, what the screen says |
| ALGORITHM | drive, from any page |
| ARP | Juno-106, Minimoog, Prophet-5: the arpeggiator (off / up / down / up and down / random) and its page: type, tempo, octaves, gate. The pedal holds it. The others: off / tremolo / wah |
| LFO | the tremolo and wah page |
| SEQ, EDIT | off / chorus / phaser, and its page |
| REC, FX | off / digital / analog delay, and its page |
| ENV, GLO | tone, decay and touch; tuning |
| SEL, PLAY | sustain pedal: held, latched (on the Hammond, the rotary speaker's speed) |
| SAVE | keeps the sound and effects for the next time |

### DREAMS

It writes a new record every time and mixes one into the next, from 122 to 134 BPM and back.

| Control | What it does |
| --- | --- |
| PLAY | starts and stops the set (PRESETS is locked while it plays) |
| KNOB1-KNOB4 | POWER, FILTER, DRIVE, TEMPO; on the second page STYLE, RIFF, SPACE |
| ARP, SEL | into the break and out of it; a snare roll while held |
| SEQ, REC | the next record; the style (automatic, new wave, Berlin) |
| First seven white keys | kick, hats, snare, bass, synth, strings, riff: out or in |
| MIDI | program change 9 (value 8); CC 106-112 the seven knobs, 113 play, 114 next record, 115 break |

## Build

    ./build.sh --host && sh tests/run_tests.sh    # the simulator and its checks
    ./build.sh                                    # the package, with JieLi's toolchain and SDK

`build.sh` fetches [fm1-base](https://github.com/charlesvestal/fm1-base) at the commit in `base.lock`. Releases are built
and signed on GitHub from a tag (`.github/workflows/release.yml`).

- `app/ep.c` sounds and effects, `app/app.c` panel and screen, `app/holo.h` holograms
- `app/samples/` prepares the samples (`pcm.h`), `app/art/` the lettering, the flower and the page's pictures
- `web/` the page to play it on

## Licences

Code: [MPL-2.0](LICENSE). Recordings, their authors and licences: [app/samples/CREDITS.md](app/samples/CREDITS.md).
Lettering: Cinzel, SIL Open Font License (`app/art/fonts`).

An independent project, not affiliated with M-VAVE. M-VAVE, FM-1 and the instruments' names are trademarks of their
owners, used only to say what each sound is modelled on.
