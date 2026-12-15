#!/usr/bin/env python3
"""Render helpers for functional checks: import and call render_fx()."""
import os, subprocess, tempfile, numpy as np
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SDK = os.environ.get("BENTO_SDK", "")

def render_fx(name, x, args=(), src=None):
    """x: (n, 2) float array at 48 kHz. Returns the plugin's output, same shape."""
    src = src or os.path.join(ROOT, "src")
    d, desc = name.split("/") if "/" in name else (name, name)	# "dir/desc": another plugin in an MP_FX_LIST
    tmp = tempfile.mkdtemp()
    exe = os.path.join(tmp, "r")
    subprocess.run(["cc", "-O2", "-w", "-I", os.path.join(SDK, "include"), f'-DPLUGIN="{src}/{d}/{d}.c"',
                    f"-DDESC=mp_{desc}_desc", os.path.join(ROOT, "tools", "render.c"), "-lm", "-o", exe], check=True)
    np.asarray(x, np.float32).tofile(os.path.join(tmp, "in.raw"))
    subprocess.run([exe, os.path.join(tmp, "in.raw"), os.path.join(tmp, "out.raw"), *args], check=True)
    return np.fromfile(os.path.join(tmp, "out.raw"), np.float32).reshape(-1, 2)

def rt60(y, sr=48000, start=0.05):
    """Decay time from the energy decay curve's -5 to -25 dB slope."""
    e = np.sum(y[int(start * sr):] ** 2, 1)
    edc = 10 * np.log10(np.cumsum(e[::-1])[::-1] / np.sum(e) + 1e-30)
    a, b = np.argmax(edc < -5), np.argmax(edc < -25)
    return 60.0 * (b - a) / sr / 20.0

def db(x):
    return 10 * np.log10(np.mean(np.asarray(x, np.float64) ** 2) + 1e-30)
