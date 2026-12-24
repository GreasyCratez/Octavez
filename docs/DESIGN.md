# Octavez: design notes

No code, text or artwork was copied; no GPL / AGPL source was opened. Everything without a source below is **our own choice**.

## Source

E. Thuillier, "Real-Time Polyphonic Octave Doubling for the Guitar", Aalto University 2016: **abstract only**
(aaltodoc.aalto.fi/items/6fd2cfc9-db61-4b0a-b11f-ea8c2925509f). Taken from it: a constant-ERB, non-decimated IIR filter
bank with phase scaling was the best of the four methods compared. Everything else here was derived by us.

## The octave bank (src/octavez_bank.h)

76 complex band filters from 34 Hz to about 8.6 kHz. Band signal y = m u (size, unit phasor). Then algebra only:
+1 = m u^2, +2 = m u^4, -1 = m h with h the half angle of u, -2 = m q with q the half angle of h. **No frequency is
measured in any band and nothing drives an oscillator.**

- **Half angle without branches:** h' = normalise(h + u conj(h)). The two terms' angles average to angle(u) / 2.
- **Bands that forget:** a pair of complex resonators whose input is cancelled half a window and one window later: a
  triangular impulse response, exactly zero after 50 ms (bottom) and shorter from 320 Hz up, as the ear's bandwidth grows.
  A plain resonator bank measured up to -19 dB holes between the band centres of +1; this one stays within about 3 dB
  up to 2.6 kHz.
- **Latency by choice:** each band is given the phase of a pure delay (9.6 ms at the bottom), shorter than its own group
  delay.
- **Alignment of the low voices:** a half angle has two answers, a quarter angle four. A slow (15 ms) correlation between
  neighbours turns the quieter band round when they disagree. Sizes are held for 30 ms on the way down.
- Bands under about 1.1 kHz run at a quarter of the rate. Four bands at a time (SSE / NEON vectors).
- **Voicing (our reading):** +1 rolls off gently above 2.6 kHz, +2 above 1.1 kHz, as organ stops do.

Cost, counted by hand from the source (arithmetic only, no loads or stores): 141 four-wide operations per group of four bands
with all four voices, 13 groups per sample on average (11 at the full rate, 8 at a quarter), plus the resamplers: about 1,900 per
sample. Init (+1 and -1 only): about 1,300. STEREO doubles it.

## Round it (src/octavez_engine.h, all numbers our reading)

Faders (v/75)^2; ATTACK 20 ms to 3 s, per band, so each note of a chord swells by itself; filter 90 Hz to 18 kHz, Q 0.62 /
1.5 / 3.4 / 7.5, taken out of the path at the top of its travel; DETUNE two copies 2 to 26 cents sharp and flat on a drifting
delay tap; TILT +-6 dB round 1.1 kHz; TIGHT 18 to 198 Hz two-pole; DRIVE x / sqrt(1 + x^2) with first-order
antiderivative anti-aliasing. WIDTH adds a side signal that cancels in mono. A peak guard acts only above -1.3 dBFS.

## Measured (tests/dsp_test.cpp, 44.1 kHz, Windows PC; each has a limit in the test)

Ten-harmonic notes, one voice alone. "Unwanted" = strongest component more than 3 % from a wanted partial, below the
strongest wanted one.

| | A1 | A2 | A3 | A4 | A5 |
|---|---|---|---|---|---|
| -2, unwanted dB | -16 | -78 | -68 | -59 | -80 |
| -1 | -81 | -81 | -74 | -63 | -78 |
| +1 | -8 | -30 | -34 | -33 | -38 |
| +2 | -12 | -26 | -31 | -37 | -41 |

Pitch error under 0.1 cent (0.4 cent for -2 of A1), level ripple 0.1 dB or less. For the octaves up these are sums of the note's own
harmonics, so still harmonics of the played note; the worst component off that grid is -58 dB or lower. On A1 the upper
harmonics lie closer (55 Hz) than a band is wide, so the input shines through.

| Chord, unwanted dB | -2 | -1 | +1 | +2 |
|---|---|---|---|---|
| C4 E4 G4 | -19 | -23 | -17 | -16 |
| A3 C4 E4 G4 | -15 | -20 | -13 | -9 |
| A2 E3 A3 | -26 | -31 | -16 | -13 |

**The weak spot:** +2 on dense chords. Longer windows made it purer and the onset 30 ms and more; we chose the feel.
The limits in the test are these results plus a margin, set after measuring; an earlier guess at stricter ones was not met.

| Onset to half level, ms | 55 Hz | 100 | 200 | 400 | 1000 | 3000 |
|---|---|---|---|---|---|---|
| -1 | 10.6 | 10.0 | 10.2 | 8.1 | 5.2 | 2.2 |
| +1 | 9.7 | 11.7 | 10.9 | 9.5 | 5.5 | 2.0 |
| +2 | 12.5 | 12.9 | 13.3 | 10.2 | 6.6 | - |

Snare: half of the energy is out after 13 ms dry, 31 ms on -1 / -2, 45 ms on +1, 32 ms on +2.
Knob sweeps: no step above -74 dB. DC -89 dB. Engage: -68 dB, the steady signal itself -70 dB. DRIVE aliasing -68 dB or lower.
CPU: 1.2 to 2.5 % of one PC core per program, 2.8 % for the worst (Deep Kit, STEREO on, two banks); up to 3.4 % was seen while the
PC was busy with other builds.

## The face

A white die-cast box with a red field and dot screen, eight touch-playable faders, DRY FX and Q buttons with lamps, a level
knob with eight lamps in 6 dB steps, STEREO and Engage footswitches. OCTAVEZ is drawn by tools/wordmark.py, with the
Greasy.wtf mark and our own print of organ pipes made of stacked records.

STEREO is touch only on the PEDAL page: the other sixteen controls fill the four Q-Link columns.

## Changes to this copy of the stomp3d kit

`s3_bake.py`: fader shape "peg", knob shape "pot". `skin.py`: faders without a value window, `glow_box` for tightly spaced
lamps, `min_w` (a fader's touch width), `hit` (a knob's touch box smaller than its cap). The gate is unchanged. Upright words are registered letter by letter (face3d.upright), because the gate reads a tall narrow box's
size across its diagonal and the perspective falsifies that.
