#!/usr/bin/env python3
"""Extrae la curva del modelo (cian) y del objetivo (malva) de un grafico de soundguys.com.

Calibracion (formato de imagen de 987 px de ancho): x = 312.5 + 266.5*log10(f/100),
y = 251.3 - 6.56*dB  (dB relativos).
"""
import numpy as np

X100, PX_DEC = 312.5, 266.5
Y0, PX_PER_DB = 251.3, 6.56
Y_MIN, Y_MAX = 100, 428


def extract_columns(rgb):
    im = rgb.astype(float)
    r, g, b = im[..., 0], im[..., 1], im[..., 2]
    cyan_w = np.clip(np.minimum(g, b) - r - 40, 0, None)
    mauve_w = np.clip((r - g) - 8, 0, None) * ((r > 45) & (b > g)).astype(float)
    ys = np.arange(rgb.shape[0])
    W = rgb.shape[1]
    cy = np.full(W, np.nan)
    mv = np.full(W, np.nan)
    for x in range(W):
        wc = cyan_w[Y_MIN:Y_MAX, x]
        if wc.sum() > 60:
            cy[x] = (wc * ys[Y_MIN:Y_MAX]).sum() / wc.sum()
        wm = mauve_w[Y_MIN:Y_MAX, x]
        if wm.sum() > 20:
            mv[x] = (wm * ys[Y_MIN:Y_MAX]).sum() / wm.sum()
    return cy, mv


def to_db(y):
    return (Y0 - y) / PX_PER_DB


def sample(col, freqs):
    """Interpola una columna (con huecos) a las frecuencias pedidas."""
    x = X100 + PX_DEC * np.log10(freqs / 100.0)
    xs = np.arange(len(col))
    ok = ~np.isnan(col)
    return np.interp(x, xs[ok], col[ok])
