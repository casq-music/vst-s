**v1.2.0-fix:** Vision now keeps a steady frame rate (30 / 45 / 60 / 90 fps by quality, never below 20) and no longer drops frames when you change a setting.

CASQ plugins v1.2.0: **Spice**, **Crystals**, **Crystals Link**, **Apex**, **Balance** (+ app), **Mirror**, **MixPal** and **Vision** (VST3, Windows and macOS).

Two downloads: **CASQ-Plugins-v1.2.0-Windows.zip** and **CASQ-Plugins-v1.2.0-macOS.zip**, with one folder per plugin.

### New
- **Vision**: audio analyzer with 9 modules (Spectrum, Spectrogram, Vectorscope, Loudness, Meters, Oscilloscope, Stereo Bands, Notes and an experimental Visualizer), Peak/RMS modes, zoom, presets and a quality selector for CPU.
- **MixPal**: mix assistant. On each track it recommends EQ, compression and levels; the Hub detects clashes between tracks and processes the master. 36 genre/subgenre profiles and your own references.
- **Crystals Link**: put it on a MIDI track and it sends your notes to Crystals in Ableton Live.
- **Balance app** (Windows): headphone correction outside the DAW, so it is never part of an export.

### Updated
- **Crystals**: Glide (also controllable from Crystals Link) and Link input.
- **Mirror**: End knob, pitch bend, REC from the sidechain, and drag & drop of recorded clips.

| Plugin | What it is |
|---|---|
| Spice | Saturation with 6 curves, tone control and 4x oversampling |
| Crystals | Harmonic resonator with 7 resonance types |
| Crystals Link | MIDI track instrument that sends your notes to Crystals |
| Apex | Mixing and mastering suite with 21 modules (Core, Modern, Vintage) |
| Balance | Headphone correction (SoundID-style), as plugin and as Windows app |
| Mirror | Resynthesis synth: recreates any sample as a playable instrument |
| MixPal | Mix assistant: per-track recommendations, clash detection and master processing |
| Vision | Audio analyzer with 9 modules |

## Install

**Windows:** unzip `CASQ-Plugins-v1.2.0-Windows.zip` and copy each `.vst3` folder to `C:\Program Files\Common Files\VST3\`.
`Balance.exe` (in the Balance folder) is the standalone app.

**macOS** (universal: Intel and Apple Silicon): unzip `CASQ-Plugins-v1.2.0-macOS.zip` and copy each `.vst3` to `~/Library/Audio/Plug-Ins/VST3/`.
The plugins are not notarized by Apple; if your DAW blocks them, run in Terminal:

```
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/<Plugin>.vst3
```

Then rescan plugins in your DAW. Each zip also includes an `INSTALL.txt`. See the README for the full feature list.
