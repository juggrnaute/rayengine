#pragma once
// Which thread holds which sums of a matrix tile, as shaders/raydenoiser/Elements.hlsl asks the card (docs/plans/raydenoiser-registers.md).
// No GPU: the answers are read here, and tested.
#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    constexpr uint32_t kRayDenoiserElementThreads = 128, kRayDenoiserElementAnswers = 9;   // (Elements.hlsl's)

    // The element (row x 16 + column) that Conv3x3_8Fast.hlsl's Finish4 takes a thread's k-th to be: NVIDIA's order.
    constexpr uint32_t RayDenoiserExpectedElement(uint32_t thread, uint32_t k)
    {
        const uint32_t lane = thread % 32;
        return (lane / 4 + 8 * (k / 4)) * 16 + (lane % 4) * 2 + (k & 1) + ((k & 2) ? 8 : 0);
    }

    // Whether the card's answers are what the kernels that read the registers rely on.
    inline bool RayDenoiserElementsFit(const std::vector<uint32_t>& answers)
    {
        if (answers.size() != size_t(kRayDenoiserElementThreads) * kRayDenoiserElementAnswers)
            return false;
        for (uint32_t thread = 0; thread < kRayDenoiserElementThreads; ++thread)
        {
            const uint32_t* a = &answers[size_t(thread) * kRayDenoiserElementAnswers];
            for (uint32_t k = 0; k < 8; ++k)
                if (a[k] != RayDenoiserExpectedElement(thread, k))
                    return false;
            if (a[8] != (thread ^ 1))
                return false;
        }
        return true;
    }

    // One thread's answers for the log: "row.column" for each element (-: none), then its neighbour.
    inline std::string DescribeRayDenoiserElements(const std::vector<uint32_t>& answers, uint32_t thread)
    {
        std::string text = std::to_string(thread) + ":";
        for (uint32_t k = 0; k < 8; ++k)
        {
            const uint32_t e = answers[size_t(thread) * kRayDenoiserElementAnswers + k];
            text += e < 256 ? " " + std::to_string(e / 16) + "." + std::to_string(e % 16) : std::string(" -");
        }
        return text + " (" + std::to_string(answers[size_t(thread) * kRayDenoiserElementAnswers + 8]) + ")";
    }
}
