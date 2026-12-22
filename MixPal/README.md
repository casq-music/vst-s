# MixPal

Mix assistant. One plugin, two modes:

## TRACK (on each track)

1. Choose what the track is, or leave **Auto** and MixPal recognises it (kick, snare, hats, drums, sub, mid bass,
   lead, pad, vocal, FX).
2. Play the track and press **LISTEN** (~8 s of sound).
3. MixPal **recommends** what to do on that track, with values: high-pass, EQ cuts/boosts (with Q), resonances,
   compression (ratio, attack, release, threshold) and saturation.

The track sounds exactly the same: MixPal only recommends. **PREVIEW** lets you hear the recommendation (A/B,
level-matched) before doing it with your own plugins. The EQ curve can be edited by dragging its nodes
(mouse wheel = Q, double click = reset).

## HUB (one on the master)

1. Choose the genre and style (or load up to 3 **reference tracks**).
2. Play the drop and press **ANALYZE MIX** (~20 s).
3. MixPal sees every track with MixPal and shows (changing the style or reference afterwards updates everything, no need to analyse again; MY STYLE / HEARD switches between your style and the one MixPal detected):
   - **Level of each track** vs. what the style expects (the advice also appears on each track's MixPal).
   - **Clashes** between tracks (e.g. Kick vs Sub at 45-56 Hz) and which one should make room.
     The track that yields can hear the fix in PREVIEW (a dynamic band keyed by the other track).
   - **Tonal balance** of the mix vs. the style or your reference, by region.
   - **What it sounds like** (genre/style recognised from the spectrum and the project tempo).
4. The **master** is processed here (PROCESS): tonal EQ, glue compression, mono bass, width and a limiter that
   adjusts itself to the target loudness (-1 dB ceiling).

MixPal never separates audio: each track's MixPal listens to that track as it is, so there are no separation
artifacts.

## Styles

| Genre | Styles |
|---|---|
| Dubstep | General, Colour Bass, Tearout, Riddim, Melodic Dubstep, Brostep |
| Drum & Bass | General, Liquid, Neurofunk, Jump Up, Dancefloor, Jungle |
| House | General, Tech House, Deep House, Bass House, Progressive House, Future House |
| Trap / Hip-Hop | General, Hybrid Trap, Festival Trap, Drill, Phonk, Boom Bap |
| Future Bass | General, Kawaii, Melodic Bass, Wave, Future Garage, Chillstep |
| Pop | General, Dance Pop, Electropop, Hyperpop, Indie Pop, R&B |

The style profiles are starting points; comparing against your own references is the most accurate option.

## Tests

`tests/dsp_test.cpp` (no JUCE): filters, EBU R128 loudness, analyzer, instrument recognition, recommendations
(mud and resonances), compressor, frequency sidechain, limiter, clashes, levels, style recognition, master
assistant, reference analysis and stability.
