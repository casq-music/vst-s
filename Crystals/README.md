# Crystals — resonador armónico

Plugin VST3 pensado para colour bass: convierte cualquier sonido (un bajo, un loop, ruido)
en algo tonal y afinado a la escala que elijas.

## Cómo funciona

Hay un banco de filtros pasabanda muy angostos, uno por cada nota de la escala y en cada
octava del rango elegido. El audio que entra hace "sonar" esos filtros, y su suma es la
señal resonada. Los filtros son de doble precisión (TPT/Cytomic) y se recalculan en bloques
de 256 muestras con parámetros suavizados, para que mover los knobs no haga clics.

## Controles

| Control | Qué hace |
|---|---|
| **Type** | Tipo de resonancia (forma de onda de cada nota): **Glass** (puro), **Saw** (todos los armónicos, brillante), **Square** (solo impares, hueco), **Bell** (parciales inarmónicos, metálico), **String** (cuerda pulsada), **Sub** (suma la octava de abajo, ideal para colour bass), **Vowel** (formantes de voz "a") |
| **Depth** | Mezcla entre la señal original y la resonada (potencia constante) |
| **Decay** | Cuánto tarda cada resonancia en caer 60 dB (0.05 a 6 s) |
| **Spread** | Desafina L y R en sentidos opuestos: ancho estéreo |
| **Root / Scale** | Tónica y escala (Maj/Min, pentatónicas, modos, blues, etc.) |
| **Notas (botones)** | Activa o apaga notas a mano; al tocarlas pasa a la escala "Custom" |
| **MIDI** | Las notas que tocas en el teclado definen las notas del resonador |
| **Shift** | Desplaza todo el banco de -12 a +12 semitonos (continuo) |
| **Drift** | Movimiento lento y orgánico de la afinación de cada nota |
| **Tilt** | Inclina el volumen: más graves o más agudos |
| **Range** | Nota más grave y más aguda que pueden sonar |
| **Out** | Volumen de salida |
| **Presets** | Barra superior `< nombre > SAVE`: Init, presets de fábrica y los tuyos. SAVE permite guardar, guardar como nuevo, borrar y abrir la carpeta (`%APPDATA%\CASQ\Crystals\Presets`) |

## Aviso sobre MIDI en Ableton Live

Live **no envía MIDI a los efectos de audio** VST. El modo MIDI funciona en otros
programas (y en la app Standalone), pero en Live usa los botones de notas o la escala.
Si lo quieres con teclado en Live, se puede resolver más adelante con un dispositivo
Max for Live que reenvíe las notas.

## Pruebas del motor de audio

El motor no depende de JUCE y tiene pruebas propias (afinación, caída exacta de 60 dB,
selectividad, estabilidad con parámetros extremos, ausencia de clics y uso de CPU):

```
g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/ResonatorBank.cpp -o dsp_test && ./dsp_test
```

GitHub las ejecuta automáticamente en cada subida.

## Compilar e instalar

Igual que Spice: descarga el artefacto **Crystals-VST3-Windows** desde la pestaña
Actions del repositorio, o compila con CMake (ver `../Spice/README.md`).
Copia la carpeta `Crystals.vst3` a `C:\Program Files\Common Files\VST3\` y haz Rescan en Live.
