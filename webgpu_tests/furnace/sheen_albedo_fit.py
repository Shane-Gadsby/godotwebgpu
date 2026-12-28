#!/usr/bin/env python3
"""Checks sheen_directional_albedo(), the fit the scene shaders use for how much the sheen lobe reflects (task 1103),
against a numerical integral of the lobe itself: D of Estevez and Kulla ("Production Friendly Microfacet Sheen BRDF",
2017, as given by glTF's KHR_materials_sheen), V of Neubelt and Pettineo (2013).

What matters is what the surface then reflects under light from all around: the lobe, divided by the fit where the fit
is above 1, plus a white base dimmed by the fit (clamped to 1). That may not exceed what arrives. The coefficients are read out of the shader source, so that a change
there is what gets checked. Needs numpy.
"""

import pathlib
import re
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHADERS = ["servers/rendering/renderer_rd/shaders/scene_forward_lights_inc.glsl", "drivers/gles3/shaders/scene.glsl"]


def fit_from(path):
    source = (ROOT / path).read_text()
    body = source[source.index("float sheen_directional_albedo(") :]
    body = body[: body.index("\n}")]
    lines = [line.strip().rstrip(";") for line in body.split("\n")[1:] if not line.strip().startswith("//")]

    def fit(mu, r):
        env = {"mu": mu, "r": r, "exp": np.exp, "abs": np.abs}
        for line in lines:
            if line.startswith("return "):
                return eval(line[len("return ") :], env)
            name, expression = re.match(r"float (\w+) = (.*)", line).groups()
            env[name] = eval(expression, env)

    return fit


def integral(mu, r, n=600):
    alpha = r * r
    cos_l = (np.arange(n) + 0.5) / n
    phi = (np.arange(n) + 0.5) / n * np.pi
    cos_l, phi = np.meshgrid(cos_l, phi)
    sin_l = np.sqrt(1 - cos_l * cos_l)
    light = np.stack([sin_l * np.cos(phi), sin_l * np.sin(phi), cos_l], -1)
    half = light + np.array([np.sqrt(1 - mu * mu), 0, mu])
    half /= np.linalg.norm(half, axis=-1, keepdims=True)
    sin2h = np.maximum(1 - half[..., 2] ** 2, 0)
    d = (2 + 1 / alpha) * sin2h ** (0.5 / alpha) / (2 * np.pi)
    v = 1 / (4 * (cos_l + mu - cos_l * mu))
    # phi runs over half the circle.
    return float((d * v * cos_l).sum() * 2 * np.pi / (n * n))


def main():
    fits = [fit_from(path) for path in SHADERS]
    worst_gain = 0.0
    worst_over = 0.0
    for r in np.linspace(0.07, 1.0, 25):
        for mu in np.concatenate([np.linspace(0.001, 0.1, 8), np.linspace(0.13, 1.0, 22)]):
            exact = integral(mu, r)
            for fit in fits:
                value = float(fit(mu, r))
                lobe = exact * min(1.0, 1.0 / value)
                worst_gain = max(worst_gain, lobe + 1.0 - min(value, 1.0) - 1.0)
                if exact < 1.0:
                    worst_over = max(worst_over, min(value, 1.0) - exact)
    print(
        f"a white base and sheen reflect at most {worst_gain:.4f} more than arrives; the fit reads at worst {worst_over:.4f} high"
    )
    ok = worst_gain <= 0.01 and worst_over <= 0.03
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
