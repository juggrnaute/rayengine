// RayEngine - the camera projection the denoisers are told about (DLSS Ray
// Reconstruction), shared by the C++ side (and its tests) and the shaders. D3D style, row vectors,
// not reversed: view depth z maps to hardware depth (far / (far - near)) - near * far / ((far - near) z),
// 0 at the near plane, 1 at the far one (and for sky pixels).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_DENOISER_PARAMETERS_H
#define RAY_DENOISER_PARAMETERS_H

#define DENOISER_Z_NEAR 0.01
#define DENOISER_Z_FAR 10000.0

#ifdef __cplusplus
namespace ray::shader
{
inline float DenoiserHardwareDepth(float viewZ)
#else
float DenoiserHardwareDepth(float viewZ)
#endif
{
    const float n = float(DENOISER_Z_NEAR);
    const float f = float(DENOISER_Z_FAR);
    if (!(viewZ > n))
        return 0.0f;
    if (viewZ >= f)
        return 1.0f;
    return f / (f - n) - n * f / ((f - n) * viewZ);
}
#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_DENOISER_PARAMETERS_H
