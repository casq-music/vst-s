# Spice

- **Curve**: tipo de saturación: Soft (tanh, cálida), Hard (recorte duro), Tube (asimétrica, armónicos pares),
  Tape (arcotangente, suave), Fuzz (asimétrica y agresiva), Fold (plegado de onda, metálico)
- **Low / High** (panel TONE): realce o corte de graves (estante en 120 Hz) y agudos (estante en 4.5 kHz), ±12 dB
- **Presets**: barra superior `< nombre > SAVE`. Init, presets de fábrica y los tuyos
  (se guardan en `%APPDATA%\CASQ\Spice\Presets`)
- **Drive**: cuánto empujas la señal hacia la saturación (0 a 36 dB)
- **Output**: volumen de salida para compensar el aumento del Drive (-24 a +12 dB)
- **Mix**: mezcla entre la señal original y la saturada (0 a 100 %)

La saturación se calcula con oversampling 4x (cuatro veces la frecuencia de muestreo) para que las
curvas duras no generen aliasing (distorsión digital áspera). El tono se aplica después de saturar.

---

## 0. Opción rápida: descargar el VST3 ya compilado (sin instalar nada)

Cada vez que se sube un cambio a `Spice/`, GitHub compila el plugin en la nube.

1. En el repositorio, abre la pestaña **Actions**.
2. Entra a la ejecución más reciente de **"Compilar plugins (Windows)"** (debe tener el check verde).
3. Abajo, en **Artifacts**, descarga **Spice-VST3-Windows** (necesitas haber iniciado sesión en GitHub).
4. Descomprime el zip: dentro está la carpeta `Spice.vst3`. Sigue desde la sección 3 (Instalar en Ableton Live).

También puedes lanzar una compilación a mano: **Actions → Compilar plugins (Windows) → Run workflow**.

El `.vst3` no se guarda en el repositorio, solo el código. Los archivos compilados se descargan desde Actions.

Las secciones siguientes son para compilar en tu propio PC.

## 1. Herramientas que necesitas (Windows)

1. **Visual Studio 2022 Community** (gratis): https://visualstudio.microsoft.com/
   Al instalar, marca la carga de trabajo **"Desarrollo para el escritorio con C++"**.
2. **CMake** (3.22 o superior): https://cmake.org/download/
   Durante la instalación elige "Add CMake to the system PATH".
3. **Git**: https://git-scm.com/download/win
   CMake lo usa para descargar JUCE automáticamente.

## 2. Compilar

Abre una terminal (PowerShell) dentro de la carpeta del proyecto y ejecuta:

```powershell
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

La primera vez tarda varios minutos porque descarga y compila JUCE. Las siguientes son mucho más rápidas.

Los resultados quedan en:

- Plugin: `build\Spice_artefacts\Release\VST3\Spice.vst3`
- Aplicación para probar sin Live: `build\Spice_artefacts\Release\Standalone\Spice.exe`

> Consejo: abre primero el `Spice.exe`. Si se abre la ventana con los tres knobs, la compilación salió bien.

## 3. Instalar en Ableton Live

1. Copia la carpeta `Spice.vst3` a `C:\Program Files\Common Files\VST3\`
   (Windows te pedirá permisos de administrador).
2. En Live: **Preferences → Plug-ins** y activa **"Use VST3 Plug-in System Folders"**.
3. Pulsa **Rescan** si el plugin no aparece. Lo encontrarás en el navegador, en **Plug-ins → VST3**.

Cada vez que recompiles con Live abierto, ciérralo antes de copiar el plugin nuevo (Windows bloquea el archivo mientras está en uso).

## 4. Cómo está organizado el código

| Archivo | Qué hace |
|---|---|
| `Source/PluginProcessor.cpp` | El DSP. La función `processBlock` recibe el audio y aplica la saturación. |
| `Source/PluginProcessor.h` | Declara el procesador y sus parámetros. |
| `Source/PluginEditor.cpp` | La ventana: cabecera, curva de saturación y knobs (misma estética que Crystals). |
| `Source/UI/CurveView.cpp` | Dibuja la curva entrada→salida y el nivel actual de la entrada. |
| `CMakeLists.txt` | Define el plugin y descarga JUCE. |

## 5. Experimentos para aprender

1. **Cambia el tipo de saturación** en `processBlock`. Prueba reemplazar `std::tanh (dry * drive)` por un clipping duro: `juce::jlimit (-1.0f, 1.0f, dry * drive)`. Escucha la diferencia.
2. **Agrega un parámetro nuevo**, por ejemplo un filtro de tono: declara el parámetro en `createParameterLayout`, léelo en `processBlock` y agrega un knob en el editor.
3. **Agrega oversampling** (`juce::dsp::Oversampling`) para reducir el aliasing cuando el Drive está muy alto.

## 6. Subirlo a GitHub

```powershell
git init
git add .
git commit -m "Primer plugin: Spice"
git branch -M main
git remote add origin https://github.com/TU_USUARIO/spice.git
git push -u origin main
```
