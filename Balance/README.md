# Balance — corrección de audífonos

Corrige la respuesta en frecuencia de tus audífonos hacia una referencia neutra, para mezclar con
una respuesta lo más plana posible (la idea de SoundID Reference o Sonarworks, pero con presets
que tú agregas).

Se usa en el bus **Master** de Live, como último efecto de la cadena.

## Cómo funciona

1. Cada preset guarda la **desviación** del audífono respecto a su objetivo (medida − objetivo, en dB),
   por canal (L y R).
2. Balance calcula la corrección inversa, suaviza el ruido de la medición y la convierte en un filtro FIR
   de alta resolución (16384 coeficientes a 44.1/48 kHz).
3. El filtro se aplica con convolución, de forma estéreo (L y R se corrigen por separado).

## Controles

| Control | Qué hace |
|---|---|
| **Preset** | Elige tus audífonos. `<` y `>` pasan al anterior y al siguiente |
| **Strength** | Qué parte de la corrección (en dB) se aplica. 100 % = corrección completa |
| **Bass / Treble** | Ajusta el objetivo: más o menos graves (bajo ~120 Hz) o agudos (sobre ~6 kHz) |
| **Max boost** | Tope de realce en dB (los recortes no se limitan salvo extremos). Evita sobreexcitar valles |
| **Safe highs** | Por encima de ~7 kHz no realza valles (cambian con cada oído y cada ajuste). Los picos sí se recortan |
| **Linear phase** | Sin distorsión de fase: la más fiel. Añade ~170 ms de latencia (Live la compensa al mezclar) |
| **Zero latency** | Fase mínima, sin latencia: úsalo para grabar o tocar en vivo |
| **L / R separate** | Corrige cada canal con su propia curva (por defecto). **Average** usa el promedio |
| **Bypass** | Compara con y sin corrección, alineado en tiempo |

El gráfico muestra en violeta la desviación del audífono, en cian la corrección y en blanco el
resultado (debería quedar cerca de 0 dB). El headroom que indica es la atenuación global necesaria para
que la corrección nunca suba de 0 dB y no sature.

## Agregar tus propios presets

### Opción 1: me mandas la imagen
Mándame la imagen del gráfico de respuesta (crinacle.com/graphs, soundguys, rtings, squig.link...). Yo la
digitalizo, genero el `.json`, lo agrego a `Balance/Presets/` y GitHub compila el plugin con el preset incluido.

### Opción 2: lo agregas tú, sin compilar
Deja un archivo `.json` en la carpeta de presets de usuario y pulsa **Rescan**:

`%APPDATA%\CASQ\Balance\Presets`  (el botón **Folder** la abre)

Formato:

```json
{
  "format": 1,
  "name": "Mis audifonos",
  "category": "Over-ear",
  "source": "de donde sale la medicion",
  "note": "texto libre",
  "freq_hz":  [20, 25, 31.5, 40, "..."],
  "left_db":  [ 3.2, 3.1, 2.8, 2.5, "..." ],
  "right_db": [ 3.0, 3.0, 2.7, 2.4, "..." ]
}
```

- `left_db` / `right_db` = respuesta del audífono **menos** su objetivo, en dB (positivo = suena más fuerte
  que el objetivo en esa frecuencia). `right_db` es opcional (si falta se usa el izquierdo para ambos).
- Las frecuencias deben ser crecientes y las tres listas tener la misma longitud.
- Se recomienda dejar 0 dB alrededor de 1 kHz.
- Si el archivo tiene algún error, Balance lo indica en la parte baja de la ventana.

## Límites que conviene conocer

- Los gráficos son una medición de **una unidad** en un maniquí o acoplador: tu oreja, el ajuste de las
  almohadillas y las diferencias entre unidades cambian la respuesta, sobre todo por encima de ~6 kHz.
  Por eso Balance suaviza más los agudos, no realza valles agudos y apaga la corrección sobre 16 kHz.
- Digitalizar una imagen tiene una precisión de ~0.2 dB: suficiente para corregir tendencias, no
  para equivaler a una calibración individual con micrófono.
- Para los gráficos de crinacle, la línea negra se interpreta como el objetivo.

## Pruebas del motor

```
g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/FilterDesigner.cpp -o dsp_test && ./dsp_test
```

GitHub las ejecuta en cada subida.

## Generar presets desde imágenes (herramienta)

`../tools/make_presets.py` (requiere Python, Pillow y numpy):

```
python3 tools/make_presets.py crinacle  imagen.png "Nombre"
python3 tools/make_presets.py soundguys imagen.png "Nombre"
```
