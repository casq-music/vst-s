First release of the CASQ plugins: **Spice**, **Crystals**, **Apex** and **Balance** (VST3).

| Plugin | What it is |
|---|---|
| Spice | Saturation with 6 curves, tone control and 4x oversampling |
| Crystals | Harmonic resonator with 7 resonance types |
| Apex | Mixing and mastering suite with 21 modules (Core, Modern, Vintage) |
| Balance | Headphone correction (SoundID-style) for mixing on a flat response |

## Install

**Windows:** unzip `<Plugin>-v1.0.0-Windows.zip` and copy the `.vst3` folder to `C:\Program Files\Common Files\VST3\`.

**macOS** (universal: Intel and Apple Silicon): unzip `<Plugin>-v1.0.0-macOS.zip` and copy the `.vst3` to `~/Library/Audio/Plug-Ins/VST3/`.
The plugins are not notarized by Apple; if your DAW blocks them, run in Terminal:

```
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/<Plugin>.vst3
```

Then rescan plugins in your DAW. See the README for the full feature list.
