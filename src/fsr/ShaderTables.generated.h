// Made by tools/fsr/pack_shaders.py: FSR 3.1's compiled Vulkan shaders (Shaders.bin) as AMD's SDK looks them up.
// From the AMD FidelityFX SDK v1.1.4, Copyright (C) 2024 Advanced Micro Devices, Inc., MIT (licenses/FidelityFX-SDK-LICENSE.txt).
#pragma once
#include <stdint.h>

extern "C" const unsigned char ray_fsr_shaders[];

static const char* kList0[] = { "cbFSR3Upscaler" };
static const uint32_t kList1[] = { 12 };
static const uint32_t kList2[] = { 1 };
static const uint32_t kList3[] = { 0 };
static const char* kList4[] = { "r_input_exposure", "r_dilated_reactive_masks", "r_input_motion_vectors", "r_internal_upscaled_color", "r_farthest_depth_mip1", "r_luma_instability", "r_input_color_jittered" };
static const uint32_t kList5[] = { 0, 1, 2, 3, 5, 7, 8 };
static const uint32_t kList6[] = { 1, 1, 1, 1, 1, 1, 1 };
static const uint32_t kList7[] = { 0, 0, 0, 0, 0, 0, 0 };
static const char* kList8[] = { "rw_internal_upscaled_color", "rw_upscaled_output", "rw_new_locks" };
static const uint32_t kList9[] = { 9, 10, 11 };
static const uint32_t kList10[] = { 1, 1, 1 };
static const uint32_t kList11[] = { 0, 0, 0 };
static const char* kList12[] = { "s_LinearClamp" };
static const uint32_t kList13[] = { 1001 };
static const char* kList14[] = { "r_input_exposure", "r_dilated_reactive_masks", "r_input_motion_vectors", "r_internal_upscaled_color", "r_lanczos_lut", "r_farthest_depth_mip1", "r_luma_instability", "r_input_color_jittered" };
static const uint32_t kList15[] = { 0, 1, 2, 3, 4, 5, 7, 8 };
static const uint32_t kList16[] = { 1, 1, 1, 1, 1, 1, 1, 1 };
static const uint32_t kList17[] = { 0, 0, 0, 0, 0, 0, 0, 0 };
static const char* kList18[] = { "r_input_exposure", "r_dilated_reactive_masks", "r_dilated_motion_vectors", "r_internal_upscaled_color", "r_farthest_depth_mip1", "r_luma_instability", "r_input_color_jittered" };
static const char* kList19[] = { "r_input_exposure", "r_dilated_reactive_masks", "r_dilated_motion_vectors", "r_internal_upscaled_color", "r_lanczos_lut", "r_farthest_depth_mip1", "r_luma_instability", "r_input_color_jittered" };
static const char* kList20[] = { "rw_internal_upscaled_color", "rw_new_locks" };
static const uint32_t kList21[] = { 9, 11 };
static const uint32_t kList22[] = { 1, 1 };
static const uint32_t kList23[] = { 0, 0 };
static const char* kList24[] = { "cbGenerateReactive" };
static const uint32_t kList25[] = { 5 };
static const char* kList26[] = { "r_input_opaque_only", "r_input_color_jittered" };
static const uint32_t kList27[] = { 0, 1 };
static const char* kList28[] = { "rw_output_autoreactive" };
static const uint32_t kList29[] = { 2 };
static const uint32_t kList30[] = { 6 };
static const char* kList31[] = { "r_dilated_reactive_masks", "r_dilated_motion_vectors", "r_dilated_depth", "r_internal_upscaled_color" };
static const uint32_t kList32[] = { 0, 1, 2, 3 };
static const uint32_t kList33[] = { 1, 1, 1, 1 };
static const uint32_t kList34[] = { 0, 0, 0, 0 };
static const char* kList35[] = { "rw_upscaled_output" };
static const uint32_t kList36[] = { 9 };
static const char* kList37[] = { "r_input_exposure", "r_dilated_reactive_masks", "r_dilated_motion_vectors", "r_luma_history", "r_current_luma" };
static const uint32_t kList38[] = { 0, 1, 2, 4, 6 };
static const uint32_t kList39[] = { 1, 1, 1, 1, 1 };
static const uint32_t kList40[] = { 0, 0, 0, 0, 0 };
static const char* kList41[] = { "rw_luma_history", "rw_luma_instability" };
static const uint32_t kList42[] = { 7, 8 };
static const char* kList43[] = { "cbFSR3Upscaler", "cbSPD" };
static const uint32_t kList44[] = { 11, 12 };
static const char* kList45[] = { "r_current_luma", "r_farthest_depth" };
static const char* kList46[] = { "rw_spd_global_atomic", "rw_frame_info", "rw_spd_mip5", "rw_farthest_depth_mip1" };
static const uint32_t kList47[] = { 2, 3, 9, 10 };
static const char* kList48[] = { "cbSPD" };
static const char* kList49[] = { "rw_spd_global_atomic" };
static const uint32_t kList50[] = { 8 };
static const char* kList51[] = { "r_input_motion_vectors", "r_input_depth", "r_input_color_jittered" };
static const uint32_t kList52[] = { 0, 1, 2 };
static const char* kList53[] = { "rw_dilated_motion_vectors", "rw_dilated_depth", "rw_reconstructed_previous_nearest_depth", "rw_farthest_depth", "rw_current_luma" };
static const uint32_t kList54[] = { 3, 4, 5, 6, 7 };
static const char* kList55[] = { "r_reconstructed_previous_nearest_depth", "r_dilated_motion_vectors", "r_dilated_depth", "r_reactive_mask", "r_transparency_and_composition_mask", "r_accumulation", "r_shading_change", "r_current_luma", "r_input_exposure" };
static const uint32_t kList56[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
static const uint32_t kList57[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static const uint32_t kList58[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static const char* kList59[] = { "rw_dilated_reactive_masks", "rw_new_locks", "rw_accumulation" };
static const char* kList60[] = { "cbRCAS" };
static const uint32_t kList61[] = { 4 };
static const char* kList62[] = { "r_input_exposure", "r_rcas_input" };
static const char* kList63[] = { "r_spd_mips" };
static const char* kList64[] = { "rw_shading_change" };
static const char* kList65[] = { "r_current_luma", "r_previous_luma", "r_dilated_motion_vectors", "r_input_exposure" };
static const char* kList66[] = { "rw_spd_global_atomic", "rw_spd_mip0", "rw_spd_mip1", "rw_spd_mip2", "rw_spd_mip3", "rw_spd_mip4", "rw_spd_mip5" };
static const uint32_t kList67[] = { 4, 5, 6, 7, 8, 9, 10 };

union RayFsrKey
{
    struct
    {
        uint32_t FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE : 1;
        uint32_t FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT : 1;
        uint32_t FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS : 1;
        uint32_t FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS : 1;
        uint32_t FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH : 1;
        uint32_t FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING : 1;
    };
    uint32_t index;
};

struct RayFsrShader
{
    uint32_t blobSize;
    const unsigned char* blobData;
    uint32_t numConstantBuffers;
    const char** constantBufferNames;
    const uint32_t* constantBufferBindings;
    const uint32_t* constantBufferCounts;
    const uint32_t* constantBufferSpaces;
    uint32_t numSRVTextures;
    const char** srvTextureNames;
    const uint32_t* srvTextureBindings;
    const uint32_t* srvTextureCounts;
    const uint32_t* srvTextureSpaces;
    uint32_t numUAVTextures;
    const char** uavTextureNames;
    const uint32_t* uavTextureBindings;
    const uint32_t* uavTextureCounts;
    const uint32_t* uavTextureSpaces;
    uint32_t numSRVBuffers;
    const char** srvBufferNames;
    const uint32_t* srvBufferBindings;
    const uint32_t* srvBufferCounts;
    const uint32_t* srvBufferSpaces;
    uint32_t numUAVBuffers;
    const char** uavBufferNames;
    const uint32_t* uavBufferBindings;
    const uint32_t* uavBufferCounts;
    const uint32_t* uavBufferSpaces;
    uint32_t numSamplers;
    const char** samplerNames;
    const uint32_t* samplerBindings;
    const uint32_t* samplerCounts;
    const uint32_t* samplerSpaces;
    uint32_t numRTAccelerationStructures;
    const char** rtAccelerationStructureNames;
    const uint32_t* rtAccelerationStructureBindings;
    const uint32_t* rtAccelerationStructureCounts;
    const uint32_t* rtAccelerationStructureSpaces;
};

static const RayFsrShader g_ffx_fsr3upscaler_accumulate_pass_PermutationInfo[] = {
    { 27224, ray_fsr_shaders + 0, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23508, ray_fsr_shaders + 27224, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30156, ray_fsr_shaders + 50732, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26440, ray_fsr_shaders + 80888, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27172, ray_fsr_shaders + 107328, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23456, ray_fsr_shaders + 134500, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30120, ray_fsr_shaders + 157956, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26404, ray_fsr_shaders + 188076, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27296, ray_fsr_shaders + 214480, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23580, ray_fsr_shaders + 241776, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30228, ray_fsr_shaders + 265356, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26512, ray_fsr_shaders + 295584, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27012, ray_fsr_shaders + 322096, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23296, ray_fsr_shaders + 349108, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 29944, ray_fsr_shaders + 372404, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26228, ray_fsr_shaders + 402348, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26960, ray_fsr_shaders + 428576, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23244, ray_fsr_shaders + 455536, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 29908, ray_fsr_shaders + 478780, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26192, ray_fsr_shaders + 508688, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27084, ray_fsr_shaders + 534880, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 23368, ray_fsr_shaders + 561964, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30016, ray_fsr_shaders + 585332, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 26300, ray_fsr_shaders + 615348, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_accumulate_pass_IndirectionTable[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 4, 5, 6, 7, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 16, 17, 18, 19, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 16, 17, 18, 19 };
#define g_ffx_fsr3upscaler_accumulate_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_accumulate_pass_PermutationInfo
#define g_ffx_fsr3upscaler_accumulate_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_accumulate_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_accumulate_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_accumulate_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_accumulate_pass_16bit_PermutationInfo[] = {
    { 28008, ray_fsr_shaders + 641648, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24292, ray_fsr_shaders + 669656, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30940, ray_fsr_shaders + 693948, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27224, ray_fsr_shaders + 724888, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 28012, ray_fsr_shaders + 752112, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24296, ray_fsr_shaders + 780124, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30960, ray_fsr_shaders + 804420, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27244, ray_fsr_shaders + 835380, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 28080, ray_fsr_shaders + 862624, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24364, ray_fsr_shaders + 890704, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 31012, ray_fsr_shaders + 915068, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27296, ray_fsr_shaders + 946080, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 3, kList8, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27796, ray_fsr_shaders + 973376, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24080, ray_fsr_shaders + 1001172, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30728, ray_fsr_shaders + 1025252, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27012, ray_fsr_shaders + 1055980, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27800, ray_fsr_shaders + 1082992, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24084, ray_fsr_shaders + 1110792, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30748, ray_fsr_shaders + 1134876, 1, kList0, kList1, kList2, kList3, 7, kList18, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27032, ray_fsr_shaders + 1165624, 1, kList0, kList1, kList2, kList3, 8, kList19, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27868, ray_fsr_shaders + 1192656, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 24152, ray_fsr_shaders + 1220524, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 30800, ray_fsr_shaders + 1244676, 1, kList0, kList1, kList2, kList3, 7, kList4, kList5, kList6, kList7, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
    { 27084, ray_fsr_shaders + 1275476, 1, kList0, kList1, kList2, kList3, 8, kList14, kList15, kList16, kList17, 2, kList20, kList21, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_accumulate_pass_16bit_IndirectionTable[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 4, 5, 6, 7, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 16, 17, 18, 19, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 16, 17, 18, 19 };
#define g_ffx_fsr3upscaler_accumulate_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_accumulate_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_accumulate_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_accumulate_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_accumulate_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_accumulate_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_autogen_reactive_pass_PermutationInfo[] = {
    { 3868, ray_fsr_shaders + 1302560, 1, kList24, kList25, kList2, kList3, 2, kList26, kList27, kList22, kList23, 1, kList28, kList29, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_autogen_reactive_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_autogen_reactive_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_autogen_reactive_pass_PermutationInfo
#define g_ffx_fsr3upscaler_autogen_reactive_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_autogen_reactive_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_autogen_reactive_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_autogen_reactive_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_autogen_reactive_pass_16bit_PermutationInfo[] = {
    { 4020, ray_fsr_shaders + 1306428, 1, kList24, kList25, kList2, kList3, 2, kList26, kList27, kList22, kList23, 1, kList28, kList29, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_autogen_reactive_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_autogen_reactive_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_autogen_reactive_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_autogen_reactive_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_autogen_reactive_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_autogen_reactive_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_autogen_reactive_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_debug_view_pass_PermutationInfo[] = {
    { 10648, ray_fsr_shaders + 1310448, 1, kList0, kList30, kList2, kList3, 4, kList31, kList32, kList33, kList34, 1, kList35, kList25, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_debug_view_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_debug_view_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_debug_view_pass_PermutationInfo
#define g_ffx_fsr3upscaler_debug_view_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_debug_view_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_debug_view_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_debug_view_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_debug_view_pass_16bit_PermutationInfo[] = {
    { 10680, ray_fsr_shaders + 1321096, 1, kList0, kList30, kList2, kList3, 4, kList31, kList32, kList33, kList34, 1, kList35, kList25, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_debug_view_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_debug_view_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_debug_view_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_debug_view_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_debug_view_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_debug_view_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_debug_view_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_luma_instability_pass_PermutationInfo[] = {
    { 7296, ray_fsr_shaders + 1331776, 1, kList0, kList36, kList2, kList3, 5, kList37, kList38, kList39, kList40, 2, kList41, kList42, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_luma_instability_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_luma_instability_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_luma_instability_pass_PermutationInfo
#define g_ffx_fsr3upscaler_luma_instability_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_luma_instability_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_luma_instability_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_luma_instability_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_luma_instability_pass_16bit_PermutationInfo[] = {
    { 7328, ray_fsr_shaders + 1339072, 1, kList0, kList36, kList2, kList3, 5, kList37, kList38, kList39, kList40, 2, kList41, kList42, kList22, kList23, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_luma_instability_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_luma_instability_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_luma_instability_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_luma_instability_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_luma_instability_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_luma_instability_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_luma_instability_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_luma_pyramid_pass_PermutationInfo[] = {
    { 43128, ray_fsr_shaders + 1346400, 2, kList43, kList44, kList22, kList23, 2, kList45, kList27, kList22, kList23, 4, kList46, kList47, kList33, kList34, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_luma_pyramid_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_luma_pyramid_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_luma_pyramid_pass_PermutationInfo
#define g_ffx_fsr3upscaler_luma_pyramid_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_luma_pyramid_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_luma_pyramid_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_luma_pyramid_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_luma_pyramid_pass_16bit_PermutationInfo[] = {
    { 10132, ray_fsr_shaders + 1389528, 1, kList48, kList1, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 1, kList49, kList29, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_luma_pyramid_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_luma_pyramid_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_luma_pyramid_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_luma_pyramid_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_luma_pyramid_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_luma_pyramid_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_luma_pyramid_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_prepare_inputs_pass_PermutationInfo[] = {
    { 7544, ray_fsr_shaders + 1399660, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7288, ray_fsr_shaders + 1407204, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7616, ray_fsr_shaders + 1414492, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7360, ray_fsr_shaders + 1422108, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7544, ray_fsr_shaders + 1429468, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7288, ray_fsr_shaders + 1437012, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7616, ray_fsr_shaders + 1444300, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7360, ray_fsr_shaders + 1451916, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_prepare_inputs_pass_IndirectionTable[] = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7 };
#define g_ffx_fsr3upscaler_prepare_inputs_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_prepare_inputs_pass_PermutationInfo
#define g_ffx_fsr3upscaler_prepare_inputs_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_prepare_inputs_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_prepare_inputs_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_prepare_inputs_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_prepare_inputs_pass_16bit_PermutationInfo[] = {
    { 7576, ray_fsr_shaders + 1459276, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7320, ray_fsr_shaders + 1466852, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7648, ray_fsr_shaders + 1474172, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7392, ray_fsr_shaders + 1481820, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7576, ray_fsr_shaders + 1489212, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7320, ray_fsr_shaders + 1496788, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7648, ray_fsr_shaders + 1504108, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
    { 7392, ray_fsr_shaders + 1511756, 1, kList0, kList50, kList2, kList3, 3, kList51, kList52, kList10, kList11, 5, kList53, kList54, kList39, kList40, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_prepare_inputs_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7 };
#define g_ffx_fsr3upscaler_prepare_inputs_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_prepare_inputs_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_prepare_inputs_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_prepare_inputs_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_prepare_inputs_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_prepare_inputs_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_prepare_reactivity_pass_PermutationInfo[] = {
    { 13640, ray_fsr_shaders + 1519148, 1, kList0, kList1, kList2, kList3, 9, kList55, kList56, kList57, kList58, 3, kList59, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_prepare_reactivity_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_prepare_reactivity_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_prepare_reactivity_pass_PermutationInfo
#define g_ffx_fsr3upscaler_prepare_reactivity_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_prepare_reactivity_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_prepare_reactivity_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_prepare_reactivity_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_prepare_reactivity_pass_16bit_PermutationInfo[] = {
    { 13672, ray_fsr_shaders + 1532788, 1, kList0, kList1, kList2, kList3, 9, kList55, kList56, kList57, kList58, 3, kList59, kList9, kList10, kList11, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_prepare_reactivity_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_prepare_reactivity_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_prepare_reactivity_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_prepare_reactivity_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_prepare_reactivity_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_prepare_reactivity_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_prepare_reactivity_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_rcas_pass_PermutationInfo[] = {
    { 19604, ray_fsr_shaders + 1546460, 1, kList60, kList61, kList2, kList3, 2, kList62, kList27, kList22, kList23, 1, kList35, kList29, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_rcas_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_rcas_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_rcas_pass_PermutationInfo
#define g_ffx_fsr3upscaler_rcas_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_rcas_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_rcas_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_rcas_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_rcas_pass_16bit_PermutationInfo[] = {
    { 19964, ray_fsr_shaders + 1566064, 1, kList60, kList61, kList2, kList3, 2, kList62, kList27, kList22, kList23, 1, kList35, kList29, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_rcas_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_rcas_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_rcas_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_rcas_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_rcas_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_rcas_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_rcas_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_shading_change_pass_PermutationInfo[] = {
    { 4152, ray_fsr_shaders + 1586028, 1, kList0, kList29, kList2, kList3, 1, kList63, kList3, kList2, kList3, 1, kList64, kList2, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_shading_change_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_shading_change_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_shading_change_pass_PermutationInfo
#define g_ffx_fsr3upscaler_shading_change_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_shading_change_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_shading_change_pass_16bit_PermutationInfo[] = {
    { 4184, ray_fsr_shaders + 1590180, 1, kList0, kList29, kList2, kList3, 1, kList63, kList3, kList2, kList3, 1, kList64, kList2, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 1, kList12, kList13, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_shading_change_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_shading_change_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_shading_change_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_shading_change_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_shading_change_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pass_wave64_16bit_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_shading_change_pyramid_pass_PermutationInfo[] = {
    { 112716, ray_fsr_shaders + 1594364, 2, kList43, kList44, kList22, kList23, 4, kList65, kList32, kList33, kList34, 7, kList66, kList67, kList6, kList7, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_shading_change_pyramid_pass_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_PermutationInfo g_ffx_fsr3upscaler_shading_change_pyramid_pass_PermutationInfo
#define g_ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_IndirectionTable g_ffx_fsr3upscaler_shading_change_pyramid_pass_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pyramid_pass_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_PermutationKey;
static const RayFsrShader g_ffx_fsr3upscaler_shading_change_pyramid_pass_16bit_PermutationInfo[] = {
    { 10132, ray_fsr_shaders + 1707080, 1, kList48, kList1, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 1, kList49, kList61, kList2, kList3, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr },
};
static const uint32_t g_ffx_fsr3upscaler_shading_change_pyramid_pass_16bit_IndirectionTable[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
#define g_ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_16bit_PermutationInfo g_ffx_fsr3upscaler_shading_change_pyramid_pass_16bit_PermutationInfo
#define g_ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_16bit_IndirectionTable g_ffx_fsr3upscaler_shading_change_pyramid_pass_16bit_IndirectionTable
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pyramid_pass_16bit_PermutationKey;
typedef RayFsrKey ffx_fsr3upscaler_shading_change_pyramid_pass_wave64_16bit_PermutationKey;
