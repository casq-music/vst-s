# Pulse

Caja de ritmos sintetizada: 8 sonidos de batería creados desde cero (sin samples), para tocar con MIDI
en Ableton Live o haciendo clic en los pads.

## Sonidos y notas MIDI

Las notas son las de General MIDI, las mismas del Drum Rack de Live:

| Pad        | Nota (Live) | Otras notas que también lo tocan |
|------------|-------------|----------------------------------|
| Kick       | C1          | B0                               |
| Snare      | D1          | E1                               |
| Clap       | D#1         |                                  |
| Closed Hat | F#1         | G#1                              |
| Open Hat   | A#1         |                                  |
| Low Tom    | A1          | F1, G1                           |
| High Tom   | C2          | B1, D2                           |
| Perc       | C#1         | G#2, D#4, E4                     |

El Closed Hat corta al Open Hat, como en una batería real.

## Controles de cada sonido

- **M / S** (debajo de cada pad): Mute y Solo. Si hay algún Solo activo, solo suenan los que tienen Solo.
  Los pads apagados se ven oscuros, pero igual se iluminan al tocarlos
- **Wave**: la forma de onda del sonido: Sine, Triangle, Saw, Square, Pulse, FM o Noise (ruido afinado).
  Kick, toms, snare y perc: cambia el cuerpo. Hats: cambia los osciladores metálicos. Clap: le agrega un tono

- **Tune**: afinación en semitonos (±24)
- **Attack**: cuánto demora en subir el golpe (0 = seco; hasta 250 ms para golpes suaves o "en reversa").
  La caída empieza cuando termina el ataque
- **Decay**: cuánto dura el golpe (10 ms a 4 s)
- **Tone**: el carácter. Kick: cuánto barre el tono al inicio (el "punch"). Snare: cuerpo vs. ruido.
  Clap, hats y perc: brillo. Toms: barrido de tono
- **Snap**: el golpe inicial. Kick y toms: el click. Snare: el chasquido. Clap: la separación entre las palmadas
- **Drive**: saturación suave
- **Level** y **Pan**

Arriba: **Velocity** (cuánto influye la fuerza del golpe; 0 % = siempre igual) y **Volume**.

En la vista de la izquierda se dibuja la forma del golpe del sonido elegido; cambia al mover los controles.

## Presets

Init y los kits de fábrica: Deep House, Classic 808, Punchy 909, Colour Bass, Lo-Fi Dusty y Minimal Tight.
Los tuyos se guardan en `%APPDATA%\CASQ\Pulse\Presets`.

## Instalar en Ableton Live (Windows)

1. Copia la carpeta `Pulse.vst3` a `C:\Program Files\Common Files\VST3`.
2. En Live: Options → Preferences → Plug-Ins → activa "Use VST3 Plug-In System Folders" y pulsa "Rescan".
3. Arrastra Pulse (Plug-Ins → VST3 → CASQ) a una pista MIDI.
