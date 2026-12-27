# Apex — suite de mezcla y mastering

Plugin multiefectos inspirado en el flujo de trabajo de las suites de mastering modernas: una cadena de
módulos que armas, reordenas y guardas en presets. Tiene 21 módulos en tres familias.

## Cómo se usa

- **Cadena:** la fila de fichas muestra los módulos en el orden en que se procesan.
  - **+** agrega un módulo (menú CORE / MODERN / VINTAGE). Se inserta antes del Maximizer.
  - **Clic en una ficha** la selecciona y muestra sus controles abajo.
  - **El punto de color** de cada ficha es el bypass (sin clics y alineado en tiempo).
  - **`<` `>`** mueven el módulo seleccionado; **Remove** lo quita.
- **Analizador:** espectro de salida (verde) y de entrada (morado), con inclinación de 3 dB/octava
  (una mezcla equilibrada se ve plana). A la derecha: pico de salida y sonoridad LUFS momentánea.
- **In / Dry/Wet / Out:** ganancia de entrada, mezcla general entre la señal original y la procesada
  (alineada en tiempo con la cadena, sin efecto de peine) y ganancia de salida.
- **Dry/Wet por módulo:** cada módulo tiene su propio knob Dry/Wet (el último de su panel), para
  procesamiento en paralelo.
- **Gráficos de cada módulo** (a la derecha de sus controles):
  - EQs, Dynamic EQ, Match EQ, Clarity, Stabilizer, Spectral Shaper, Rebalance, Stem EQ, Vintage EQ y
    Tape: curva de respuesta en frecuencia en vivo (incluye las ganancias dinámicas).
  - Imager: vectorscopio y medidor de correlación (+1 mono, 0 muy ancho, negativo = problemas de fase).
  - Dynamics, Maximizer, Bass Control, Vintage Comp/Limiter: historial de reducción de ganancia.
  - Impact, Low End Focus, Unlimiter: historial de actividad de transitorios.
  - Exciter: curva de transferencia de cada banda.
- **VISUALS** y **ANALYZER** encienden o apagan los gráficos y el analizador. Apagados, el plugin deja
  de enviarles datos y la interfaz no los calcula: útil para ahorrar CPU en sesiones grandes.
- **Presets:** barra `< nombre > SAVE`, igual que en Spice y Crystals. Los presets guardan también la
  cadena (qué módulos y en qué orden). Carpeta: `%APPDATA%\CASQ\Apex\Presets`.

## Módulos

| Familia | Módulo | Qué hace |
|---|---|---|
| Core | Dynamic EQ | 4 bandas cuya ganancia depende del nivel de su banda (umbral + ganancia) |
| Core | Dynamics | Compresor de 3 bandas con crossovers ajustables |
| Core | Equalizer 1 / 2 | Corte de graves, estante grave, 3 campanas, estante agudo, corte de agudos |
| Core | Exciter | Armónicos en 3 bandas (Warm, Tube, Tape, Retro), con oversampling 4x |
| Core | Imager | Ancho estéreo en 3 bandas |
| Core | Match EQ | Aprende el espectro de una referencia y de tu mezcla, y ecualiza hacia la referencia |
| Core | Maximizer | Limitador con anticipación (1.5 ms) a 2x, hold para graves limpios y techo exacto |
| Modern | Bass Control | Comprime la banda grave para que el bajo se mantenga parejo (y opción mono) |
| Modern | Clarity | Rellena dinámicamente las bandas medias/agudas que quedan por debajo del promedio |
| Modern | Impact | Más o menos golpe (transitorios) en 4 bandas |
| Modern | Low End Focus | Graves con más golpe (+) o más suaves (−), y opción mono |
| Modern | Master Rebalance | Sube o baja voces, bajo y batería (aproximación) |
| Modern | Spectral Shaper | Doma resonancias y aspereza |
| Modern | Stabilizer | Lleva lentamente el balance tonal hacia un objetivo (Neutral, Warm, Bright, Bass Heavy) |
| Modern | Stem EQ | Volumen y tono por stem: voces, bajo, batería, instrumentos (aproximación) |
| Modern | Unlimiter | Recupera los picos de material sobre-limitado |
| Vintage | Vintage Comp | Compresor de válvulas con release dependiente del programa |
| Vintage | Vintage EQ | Ecualizador pasivo de válvulas (realce y atenuación de graves a la vez) |
| Vintage | Vintage Limiter | Limitador de válvulas con 6 constantes de tiempo |
| Vintage | Vintage Tape | Saturación de cinta, head bump y caída de agudos según la velocidad |

### Calidad del sonido

- **Detectores con hold:** los compresores, limitadores y módulos de transitorios miden el nivel con un
  "hold" de medio ciclo de la nota más grave de su banda. Así la ganancia no sube y baja dentro de cada
  onda del bajo, que es lo que lo distorsiona. Con un tono sostenido, la distorsión que agregan es
  prácticamente cero.
- **Saturaciones con oversampling 4x** (Exciter, Vintage Comp, Vintage EQ, Vintage Limiter, Vintage Tape):
  los armónicos que generan no vuelven como aliasing.
- **Color calibrado como equipo real:** a −6 dBFS, Tube Drive 20 % (Vintage Comp/EQ) o Color 30 %
  (Vintage Limiter) agregan ~0.3 % de distorsión. Más drive = más color. Vintage Tape con Drive 0 dB
  ≈ 1 %, como cinta a nivel nominal.

### Match EQ paso a paso
1. Agrega **Match EQ** a la cadena y selecciónalo.
2. Reproduce la canción de referencia a través del plugin y pulsa **Learn reference**; pulsa de nuevo
   (**Stop**) después de 20–60 segundos.
3. Reproduce tu mezcla y haz lo mismo con **Learn my mix**.
4. Ajusta **Amount**, **Max Change** y **Smoothing**.

## Diferencias con Ozone que conviene saber

- **Master Rebalance** y **Stem EQ** de Ozone separan voces, bajo y batería con IA. Aquí se aproximan
  con centro/lados, rangos de frecuencia y transitorios: funcionan bien para retoques, pero no aíslan
  una voz de verdad.
- No hay asistente automático ni modos IRC con nombre; el Maximizer es un limitador con anticipación
  de alta calidad con un solo carácter.
- El Maximizer limita a 2x de oversampling: atrapa la mayoría de los picos entre muestras, pero no es
  una medición "true peak" certificada. Deja el techo en −1 dB para distribución.

## Pruebas del motor

```
g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/*.cpp -o dsp_test && ./dsp_test
```

GitHub las ejecuta en cada subida.
