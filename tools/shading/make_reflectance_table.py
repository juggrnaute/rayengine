"""Makes shaders/lighting/ReflectanceTable.generated.inc: what the engine's specular lobe reflects of light from all
around, for each view angle and roughness, as two numbers (scale and bias) so that a surface's reflectance is
F0 * scale + bias. The light factors (shaders/lighting/Denoising.hlsli, MaterialFactors) read it.

The method is the split sum of Karis, "Real Shading in Unreal Engine 4" (SIGGRAPH 2013 course notes): with Schlick's
Fresnel, the reflectance integrated over the lobe is linear in F0, so the two integrals depend only on the view angle
and the roughness and can be tabulated. Worked out here for the engine's own lobe (GGX with alpha = roughness squared,
the height-correlated Smith term and Schlick's Fresnel, as shaders/Brdf.hlsli evaluates it), by sampling the lobe's
half vectors. Nothing here comes from another renderer's table or code.

Run after the lobe changes:  python tools/shading/make_reflectance_table.py   (needs numpy; a test checks the table
against the same integral worked out in C++)."""
import os
import numpy as np

SIZE = 16          # entries each way: view angle (N.V from 0 to 1) across, roughness (0 to 1) down
SAMPLES = 1 << 17


def split_sum(n_dot_v, roughness, samples=SAMPLES):
    alpha = max(roughness * roughness, 1e-4)
    a2 = alpha * alpha
    i = np.arange(samples) + 0.5
    u1 = i / samples
    u2 = (i * 0.6180339887498949) % 1.0          # a golden-ratio sequence: evenly spread
    cos_h = np.sqrt((1 - u1) / (1 + (a2 - 1) * u1))
    sin_h = np.sqrt(np.maximum(0, 1 - cos_h * cos_h))
    phi = 2 * np.pi * u2
    h = np.stack([sin_h * np.cos(phi), sin_h * np.sin(phi), cos_h], 1)
    v = np.array([np.sqrt(max(0.0, 1 - n_dot_v * n_dot_v)), 0.0, n_dot_v])
    v_dot_h = h @ v
    light = 2 * v_dot_h[:, None] * h - v
    n_dot_l = light[:, 2]
    ok = (n_dot_l > 0) & (v_dot_h > 0)
    nl = np.clip(n_dot_l, 1e-6, 1)
    g1 = n_dot_v * np.sqrt(a2 + (1 - a2) * nl * nl)
    g2 = nl * np.sqrt(a2 + (1 - a2) * n_dot_v * n_dot_v)
    smith = 2 * nl / (g1 + g2)                   # (the lobe's G over N.V, as the shader has it)
    weight = np.where(ok, smith * v_dot_h / np.maximum(cos_h, 1e-6), 0)
    fresnel = np.where(ok, (1 - np.clip(v_dot_h, 0, 1)) ** 5, 0)
    return float(np.mean(weight * (1 - fresnel))), float(np.mean(weight * fresnel))


def main():
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "shaders", "lighting",
                       "ReflectanceTable.generated.inc")
    lines = ["// Made by tools/shading/make_reflectance_table.py: don't edit. %d x %d pairs (scale, bias), rows by roughness\n"
             "// (0 to 1), across by N.V (0 to 1).\n" % (SIZE, SIZE)]
    for j in range(SIZE):
        row = []
        for i in range(SIZE):
            scale, bias = split_sum(max(i / (SIZE - 1), 1e-3), j / (SIZE - 1))
            row.append("%.5f, %.5f" % (scale, bias))
        lines.append(", ".join(row) + ",\n")
    with open(out, "w", newline="\n") as f:
        f.writelines(lines)
    print("wrote", os.path.normpath(out))


if __name__ == "__main__":
    main()
