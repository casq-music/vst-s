Claude-driven vst development

# VST's

VST3 plugins built with JUCE and CMake.

| Plugin | What it is |
|---|---|
| [Spice](Spice/) | Saturation with 6 curves, tone control and 4x oversampling |
| [Crystals](Crystals/) | Harmonic resonator with 7 resonance types |
| [Crystals Link](CrystalsLink/) | MIDI track instrument that sends your notes to Crystals in Ableton Live *(in development)* |
| [Apex](Apex/) | Mixing and mastering suite with 21 modules (Core, Modern, Vintage) |
| [Balance](Balance/) | Headphone correction (SoundID-style) for mixing on a flat response |
| [Mirror](Mirror/) | Resynthesis synth: recreates any sample as a playable instrument |
| [MixPal](MixPal/) | Mix assistant: recommends per-track EQ, compression and levels, detects clashes and processes the master *(in development)* |
| [Vision](Vision/) | Audio analyzer with 9 modules: spectrum, spectrogram, vectorscope, loudness, meters and more *(in development)* |

## Features

### Spice
- 6 saturation curves: Soft, Hard, Tube, Tape, Fuzz and Fold, with smooth crossfade between them
- Tone section with Low and High shelves to add or remove lows and highs
- Drive, Output and Mix (dry/wet)
- 4x oversampling to reduce aliasing
- Live transfer curve display
- Factory presets, Init, and saving your own presets

### Crystals
- 7 resonance types: Glass, Saw, Square, Bell, String, Sub and Vowel
- Resonances tuned to a root note and scale (or individual notes), with optional MIDI control
- Depth, Decay, Spread, Shift, Drift and Tilt controls, plus a note range
- Glowing-line visuals of the active resonances
- Factory presets (Colour Bass Stab, Metal Ring, Plucked Strings, Sub Weight, Hollow Square and more), Init, and saving your own presets

### Apex
- 21 modules inspired by modern mastering suites:
  - **Core:** Equalizer (x2), Dynamic EQ, Dynamics, Exciter, Imager, Match EQ, Maximizer
  - **Modern:** Band Bank, Bass Control, Clarity, Impact, Low End Focus, Master Rebalance, Spectral Shaper, Stabilizer, Stem EQ, Unlimiter
  - **Vintage:** Vintage Compressor, Vintage EQ, Vintage Limiter, Vintage Tape
- Build your own chain: add and remove modules, with per-module bypass
- Global dry/wet plus dry/wet on every module, phase-matched so there is no comb filtering at mid settings
- Dynamic per-module graphics (EQ curves that follow the knobs, vectorscope in Imager, gain reduction, etc.)
- Spectrum analyzer and visuals can be switched off to save CPU
- Input/output gain and loudness (LUFS) metering
- Presets that store the whole chain, Init, and saving your own presets

### Balance
- Headphone correction curves built from frequency response measurements
- Included presets: KZ EDX Pro (Sample 1, Sample 2, Average) and Focusrite Scarlett Studio HP60 MkIII
- Add your own headphones as JSON presets in `%APPDATA%\CASQ\Balance\Presets`
- High-fidelity convolution in Linear phase or Zero latency mode
- Strength, Bass, Treble and Boost controls, Safe Highs, and L/R separate or averaged correction
- Automatic headroom so the correction never clips
- Response graph showing the measurement, target and correction

### Mirror
- Resynthesis synth: load a sample and play it as an instrument
- Loads WAV, AIFF, FLAC, MP3 and OGG (up to 30 s); drag & drop onto the display
- Tell it what the sound is: Tonal, Bell, Voice, Drums, Texture or Auto (detects it)
- Two engines: additive (harmonics + noise) for pitched sounds, spectral for drums and textures
- 4 quality levels (Eco, Normal, High, Ultra) to balance detail and CPU
- Start, Speed (freeze up to 400%, independent of pitch), Loop / Ping-Pong, Coarse / Fine, Flat pitch
- Tone, Noise, Bright, Formant, Inharm and Keep Formants
- ADSR envelope with live graph, Voices (mono legato), Unison, Detune, Width, Glide, Velocity
- The sample is saved inside your Live set
- Factory presets, Init, and saving your own presets

### Vision
- 9 modules you can show together in a grid or one at a time in full screen: Spectrum, Spectrogram, Vectorscope, Loudness, Meters, Oscilloscope, Stereo Bands, Notes and an experimental Visualizer
- Peak and RMS modes in the Spectrum, Spectrogram, Meters and Oscilloscope
- EBU R128 loudness (momentary, short term, integrated, LRA, true peak, PLR) with streaming and club targets
- Spectrogram with selectable detail, speed, range, scale and colour maps
- Pitch, tuner and key detection for basses and vocals
- Quality selector (Low to Ultra) to balance detail and CPU
- CASQ colour palette with reactive glow on transients and peaks

## Download

Download the latest version from the **[Releases](../../releases/latest)** page.
Each plugin comes in a **Windows** and a **macOS** version (universal: Intel and Apple Silicon).

Development builds are available in the **Actions** tab (Artifacts section of each run).

### Windows

1. Unzip `<Plugin>-v1.1.0-Windows.zip` and copy the `.vst3` folder to `C:\Program Files\Common Files\VST3\`.
2. Rescan plugins in your DAW.

### macOS

1. Unzip `<Plugin>-v1.1.0-macOS.zip` and copy the `.vst3` file to `~/Library/Audio/Plug-Ins/VST3/`.
2. The plugins are not notarized by Apple. If your DAW blocks them or doesn't show them,
   run this in Terminal (replace `Spice` with the plugin name):

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Spice.vst3
   ```

3. Rescan plugins in your DAW.

### Updating

When installing a new version, delete the old `.vst3` files/folders from your plugin folder first
to avoid duplicates.
