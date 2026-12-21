#!/usr/bin/env python3
"""Genera los presets JSON de Balance a partir de imagenes de graficos de respuesta.

Cada preset guarda la DESVIACION del audifono respecto a su objetivo (medida - objetivo)
en dB, normalizada a 0 dB en 1 kHz, para el canal izquierdo y el derecho. Balance
aplica la correccion inversa.

  crinacle : el grafico trae la curva cruda L (azul) / R (roja). La linea negra es la
             compensacion/objetivo; la desviacion es la curva cruda menos su nivel a 1 kHz.
  soundguys: el grafico trae el modelo (cian) y el objetivo (malva); desviacion = modelo - objetivo.

Uso:
  python3 make_presets.py crinacle  imagen.png "Nombre base" [--samples 2]
  python3 make_presets.py soundguys imagen.png "Nombre"
"""
import json, re, sys, os
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import crinacle_extract as ce
import soundguys_extract as se

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Balance", "Presets")
FREQS = ce.FREQS                       # 20 Hz .. 20 kHz, 80 puntos por decada


def norm_1k(curves):
    """Resta a todas las curvas el nivel medio (de todas) entre 800 y 1250 Hz."""
    band = (FREQS >= 800) & (FREQS <= 1250)
    ref = np.mean([c[band].mean() for c in curves])
    return [c - ref for c in curves]


def hold_low(c, f_min=24.0):
    c = c.copy()
    c[FREQS < f_min] = c[np.argmin(abs(FREQS - f_min))]
    return c


def slug(s):
    return re.sub(r"[^A-Za-z0-9]+", "_", s).strip("_")


def clean(c):
    """Mediana de 5 puntos (~1/16 de octava): quita el ruido de pixeles sin tocar los picos reales."""
    pad = np.pad(c, 2, mode="edge")
    return np.median(np.stack([pad[i:i + len(c)] for i in range(5)]), axis=0)


def write(name, left, right, source, note, category):
    left, right = clean(left), clean(right)
    os.makedirs(OUT, exist_ok=True)
    data = {
        "format": 1,
        "name": name,
        "category": category,
        "source": source,
        "note": note,
        "freq_hz": [round(float(f), 2) for f in FREQS],
        "left_db": [round(float(v), 2) for v in left],
        "right_db": [round(float(v), 2) for v in right],
    }
    path = os.path.join(OUT, slug(name) + ".json")
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(data, fh, ensure_ascii=False, indent=1)
    print("escrito", os.path.relpath(path), f"(max |dev| {max(abs(left).max(), abs(right).max()):.1f} dB)")


def crinacle_curves(png, y_top_110, y0, y1):
    rgb = np.array(Image.open(png).convert("RGB"))
    L, R = ce.extract_columns(rgb, y0, y1)
    toDb = lambda y: 110 - (ce.sample(y, FREQS) - y_top_110) / ce.PX_PER_DB
    return toDb(L), toDb(R)


def run_crinacle(png, base):
    # Posiciones (px) de la linea de 110 dB y rango de busqueda de cada grafico del formato de 736 px
    charts = [("Sample 1", 86.9, 95, 262), ("Sample 2", 495.9, 503, 668)]
    raw = [crinacle_curves(png, t, a, b) for _, t, a, b in charts]
    allc = norm_1k([c for pair in raw for c in pair])
    src = "crinacle.com/graphs (digitalizado de la imagen)"
    note = "Desviacion cruda respecto a la referencia del grafico (linea negra); 0 dB a 1 kHz."
    for i, (label, *_ ) in enumerate(charts):
        write(f"{base} - {label}", hold_low(allc[2 * i]), hold_low(allc[2 * i + 1]), src, note, "IEM")
    avg = np.mean(allc, axis=0)
    write(f"{base} - Promedio", hold_low(avg), hold_low(avg), src,
          "Promedio de las 4 curvas (L/R de ambas muestras): util si no sabes cual es tu unidad.", "IEM")


def run_soundguys(png, name):
    rgb = np.array(Image.open(png).convert("RGB"))
    cy, mv = se.extract_columns(rgb)
    both = ~np.isnan(cy) & ~np.isnan(mv)
    dev_col = np.full(len(cy), np.nan)
    dev_col[both] = se.to_db(cy[both]) - se.to_db(mv[both])      # desviacion por columna
    # el objetivo queda oculto bajo el modelo cuando coinciden: se interpola la desviacion
    dev = se.sample(dev_col, FREQS)
    dev = norm_1k([dev])[0]
    write(name, dev, dev, "soundguys.com (digitalizado de la imagen)",
          "Respuesta del modelo menos la curva objetivo de SoundGuys (B&K 5128); 0 dB a 1 kHz.", "Over-ear")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        print(__doc__); sys.exit(1)
    kind, png, name = sys.argv[1:4]
    {"crinacle": run_crinacle, "soundguys": run_soundguys}[kind](png, name)
