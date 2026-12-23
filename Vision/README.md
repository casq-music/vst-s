# Vision

Audio analyzer by CASQ. Put it on any track or on the master: the audio passes through untouched.

## Modules

Turn each module on or off from the top bar. With several on, they share the window in a grid;
**double-click a module's title** (or use its `•••` menu) to see it full screen, and again to go back.
Each module has its own options in the `•••` menu.

**Order:** drag a module by its title onto another one to swap places, or use `Move earlier` / `Move later`
in its `•••` menu. The order is saved with your project.

**Zoom:** in the Spectrum (frequency, around the mouse), Vectorscope, Oscilloscope (amplitude) and Visualizer,
use the **mouse wheel** to zoom in and out.

**Reset:** double-click inside a module to restart its display (history, peaks, trails, loudness measurement) and its zoom.

| Module | What it shows | Options |
|---|---|---|
| **Spectrum** | Filled spectrum coloured by frequency, peak-hold line, glow where something jumps out | Channel (L+R, L, R, Mid, Side, L/R, M/S), Peak / RMS, slope 0 (default) / 3 / 4.5 dB/oct, response, range, peak hold |
| **Spectrogram** | Frequency over time as a heat map | Detail (FFT 1024 to 16384), speed, range, log / linear scale, colours (CASQ Heat, CASQ Spectrum, Mono), Peak / RMS |
| **Vectorscope** | Stereo image (mono = vertical, wide = horizontal), correlation | Lissajous / Polar, trail, auto gain, dot size, brightness |
| **Loudness** | EBU R128: momentary, short term, integrated, LRA, true peak, PLR, history | Target (Streaming -14, Apple -16, Club -9, Loud -7, Broadcast -23), history length, reset on play |
| **Meters** | Peak and RMS for L, R, Mid and Side, true peak, correlation and balance | Peak / RMS / both, range |
| **Oscilloscope** | Waveform, steady with trigger for short windows | Window 10 ms to 4 s, channel (L/R, Mid, Side, M/S), Peak / RMS envelope, trigger |
| **Stereo Bands** | Stereo width per frequency band, coloured by phase correlation | Number of bands |
| **Notes** | Detected note, frequency and cents, 12-note chromagram and estimated key | Tuning reference (A4 = 432 to 444) |
| **Visualizer** | Experimental: psychedelic scenes (Starburst, Tunnel, Ribbons, Kaleidoscope, Fountain) that react to the music and change at random | Fixed or random scene, how often it changes (every 15/30/60 s, on drops, or never) |

## Quality

`Low` (30 fps), `Medium` (45), `High` (60) and `Ultra` (90) change the FFT size, the frame rate and the resolution of the
spectrogram, vectorscope and visualizer. Use Low on a busy session, Ultra when you want maximum detail.

## Presets

Full View, Mixing, Mastering, Low End, Stereo, Spectrogram Focus, Minimal and Party.
