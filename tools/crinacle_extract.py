#!/usr/bin/env python3
"""Extrae las curvas L (azul) y R (roja) de un grafico de crinacle.com/graphs.

Las lineas son finas, estan comprimidas (JPEG) y donde L y R coinciden se ven
indigo oscuro, asi que no se clasifica por "azul"/"rojo" puro: se detectan
los pixeles con color (no grises), se agrupan por columna y el grupo mas rojizo
es R y el mas azulado es L. Si hay un solo grupo, L y R coinciden.

Uso como modulo: ver make_presets.py
"""
import numpy as np

# Calibracion del eje X (log) del formato de 736 px de ancho: x = X20 + PX_DEC * log10(f/20)
X20, PX_DEC = 42.5, 220.0
PX_PER_DB = 4.757
FREQS = 20.0 * 10 ** (np.arange(0, 241) / 80.0)       # 20 Hz .. 20 kHz, 80 puntos por decada
FREQS = FREQS[FREQS <= 20000.5]


def find_hlines(gray, y_lo, y_hi):
    """Filas de las lineas de rejilla horizontales con precision sub-pixel."""
    prof = (255 - gray[y_lo:y_hi, 60:700].astype(float)).mean(1)
    peaks = []
    for i in range(1, len(prof) - 1):
        if prof[i] > prof[i - 1] and prof[i] >= prof[i + 1] and prof[i] > 25:
            w = prof[i - 1:i + 2]
            off = (w[2] - w[0]) / (2 * (2 * w[1] - w[0] - w[2]) + 1e-9)
            peaks.append(y_lo + i + off)
    return peaks


def extract_columns(rgb, y0, y1):
    """Devuelve arrays (L, R) con la fila (centroide) de cada curva en cada columna."""
    im = rgb.astype(float)
    sat = im.max(2) - im.min(2)
    w = np.clip(sat - 22.0, 0, None)
    red_excess = im[..., 0] - im[..., 2]
    Wd = rgb.shape[1]
    L = np.full(Wd, np.nan)
    R = np.full(Wd, np.nan)
    for x in range(Wd):
        col = w[y0:y1, x]
        ys = np.where(col > 0)[0]
        if len(ys) == 0:
            continue
        # agrupar filas contiguas (hueco maximo 1)
        groups, start, prev = [], ys[0], ys[0]
        for y in ys[1:]:
            if y - prev > 2:
                groups.append((start, prev)); start = y
            prev = y
        groups.append((start, prev))
        cents = []
        for a, b in groups:
            yy = np.arange(a, b + 1)
            ww = col[a:b + 1]
            if ww.sum() < 25:
                continue
            rx = red_excess[y0 + a:y0 + b + 1, x]
            # Grupo alto: puede ser L y R pegadas. Se parte por el centro de masa y
            # se compara el tono de cada mitad (la mas rojiza es R).
            if b - a + 1 >= 5:
                cm = (ww * yy).sum() / ww.sum()
                up, lo = yy < cm, yy >= cm
                if ww[up].sum() > 15 and ww[lo].sum() > 15:
                    ru = (ww[up] * rx[up]).sum() / ww[up].sum()
                    rl = (ww[lo] * rx[lo]).sum() / ww[lo].sum()
                    if abs(ru - rl) > 30:
                        yu = (ww[up] * yy[up]).sum() / ww[up].sum() + y0
                        yl = (ww[lo] * yy[lo]).sum() / ww[lo].sum() + y0
                        cents.append((yu, ru, ww[up].sum()))
                        cents.append((yl, rl, ww[lo].sum()))
                        continue
            cents.append(((ww * yy).sum() / ww.sum() + y0,
                          (ww * rx).sum() / ww.sum(), ww.sum()))
        if not cents:
            continue
        if len(cents) == 1:
            L[x] = R[x] = cents[0][0]
        else:
            cents.sort(key=lambda c: -c[2])
            cents = cents[:2]
            redder = max(cents, key=lambda c: c[1])
            bluer = min(cents, key=lambda c: c[1])
            R[x], L[x] = redder[0], bluer[0]
    return L, R


def sample(col, freqs):
    x = X20 + PX_DEC * np.log10(freqs / 20.0)
    xs = np.arange(len(col))
    ok = ~np.isnan(col)
    return np.interp(x, xs[ok], col[ok])
