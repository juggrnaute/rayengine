// RayDenoiser's files read and checked without a GPU (src/render/RayDenoiserFile): the network (.rdnn) and a frame
// with PyTorch's output (.rdin), as tools/denoiser/export_engine.py writes them.
#include "render/RayDenoiserFile.h"

#include <doctest/doctest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace ray;

namespace
{
    void Put32(std::vector<uint8_t>& b, uint32_t v)
    {
        const size_t at = b.size();
        b.resize(at + 4);
        std::memcpy(b.data() + at, &v, 4);
    }

    // A small network shaped like RayDenoiser's: a layer at full size, one pooled to half size, and a last one joining
    // the half-size layer (upsampled) with the input. 3 input channels stored as 16; 3 outputs stored as 16.
    struct Layer { const char* name; uint32_t level; const char* parts; uint32_t in; uint32_t out; bool relu; };
    std::vector<uint8_t> MakeNetwork(const std::string& change = {}, uint32_t version = 1, uint64_t weightsBytes = 0)
    {
        const Layer layers[] = {
            { "e0", 0, R"([{"from":"input","mode":"direct","channels":3,"padded":16}])", 16, 16, true },
            { "e1", 1, R"([{"from":"e0","mode":"pool","channels":16,"padded":16}])", 16, 16, true },
            { "d0", 0, R"([{"from":"e1","mode":"up","channels":16,"padded":16},{"from":"input","mode":"direct","channels":3,"padded":16}])", 32, 3, false },
        };
        std::string header = R"({"source":"test","step":5,"options":["memory"],"inputs":[],"input_channels":3,"input_padded":16,"memory":0,"layers":[)";
        uint64_t at = 0;
        for (size_t i = 0; i < 3; ++i)
        {
            const Layer& l = layers[i];
            const uint64_t w = weightsBytes && i == 1 ? weightsBytes : 9ull * l.in * 16 * 2;
            const uint64_t bAt = (at + w + 255) / 256 * 256;
            header += std::string(i ? "," : "") + R"({"name":")" + l.name + R"(","level":)" + std::to_string(l.level) +
                      R"(,"parts":)" + l.parts + R"(,"out":)" + std::to_string(l.out) + R"(,"out_padded":16,"relu":)" +
                      (l.relu ? "true" : "false") + R"(,"weights":[)" + std::to_string(at) + "," + std::to_string(w) +
                      R"(],"biases":[)" + std::to_string(bAt) + R"(,32],"act_top":null})";
            at = (bAt + 32 + 255) / 256 * 256;
        }
        header += "]}";
        if (!change.empty())
        {
            const size_t colon = change.find('|');
            const std::string from = change.substr(0, colon), to = change.substr(colon + 1);
            header.replace(header.find(from), from.size(), to);
        }
        std::vector<uint8_t> b = { 'R', 'D', 'N', 'N' };
        Put32(b, version);
        Put32(b, uint32_t(header.size()));
        b.insert(b.end(), header.begin(), header.end());
        b.resize((b.size() + 255) / 256 * 256 + at, 0);
        return b;
    }
}

TEST_CASE("RayDenoiser file: a network shaped like RayDenoiser's reads")
{
    RayDenoiserFile f;
    REQUIRE(ParseRayDenoiserFile(MakeNetwork(), f) == "");
    CHECK(f.source == "test");
    CHECK(f.step == 5);
    REQUIRE(f.layers.size() == 3);
    CHECK(f.layers[1].parts[0].mode == RayDenoiserPart::Mode::Pool);
    CHECK(f.layers[1].source[0] == 0);
    CHECK(f.layers[2].parts.size() == 2);
    CHECK(f.layers[2].parts[0].mode == RayDenoiserPart::Mode::Up);
    CHECK(f.layers[2].source[0] == 1);
    CHECK(f.layers[2].source[1] == -1);   // (the input)
    CHECK(f.layers[2].InPadded() == 32);
    CHECK_FALSE(f.layers[2].relu);
}

TEST_CASE("RayDenoiser file: what it can't run is refused, saying why")
{
    RayDenoiserFile f;
    CHECK(ParseRayDenoiserFile({ 1, 2, 3 }, f).find("not a RayDenoiser network file") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork({}, 2), f).find("version 2") != std::string::npos);
    // A pooled source must be one level up; an unknown source; a third source; weights of the wrong size.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("e1","level":1|"e1","level":2)"), f).find("layer e1") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("from":"e0"|"from":"e9")"), f).find("isn't an earlier layer") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("mode":"pool"|"mode":"stride")"), f).find("direct, pool or up") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork({}, 1, 1234), f).find("the size its channels make") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("input_padded":16|"input_padded":12)"), f).find("multiple of 16") != std::string::npos);
    // Option blend: the last layer must give the keep too (here it gives the picture's 3 only).
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"blend":true)"), f).find("the keep's 1") != std::string::npos);
    // Option history_length needs the blend, 8 memory channels and 26 inputs (here none of them).
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"history_length":true)"), f).find("history_length") != std::string::npos);
    // Option demod composes its estimate inside the blend: without the blend it's refused.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"demod":true)"), f).find("demod") != std::string::npos);
    // Option footprint_inputs needs 8 memory channels and its two inputs; nearest_target hands on the estimate before the
    // blend, so it needs the blend.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"footprint":true)"), f).find("footprint_inputs") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"jittered":true)"), f).find("nearest_target") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"trust_share":true)"), f).find("trust_share") != std::string::npos);
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"light_blend":true)"), f).find("light_blend") != std::string::npos);
    // Option specular_history needs the blend, 8 memory channels and its six inputs.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"specular_history":true)"), f).find("specular_history") != std::string::npos);
    // Option blind_estimate keeps the history only through the blend: without it, refused.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"blind_estimate":true)"), f).find("blind_estimate") != std::string::npos);
    // Dropped inputs: only for a blind_estimate network, and the mask's count is the stored channels.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"full_input_channels":20,"input_mask":[65535,0])"), f).find("dropped inputs") != std::string::npos);
    // Option raw_mean averages demod's light: without demod, refused.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"raw_mean":true)"), f).find("raw_mean") != std::string::npos);
    // Option crossover splits the blended light's bands: without light_blend, refused.
    CHECK(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"crossover":true)"), f).find("crossover") != std::string::npos);
}

TEST_CASE("RayDenoiser file: the history length's and the closest depth test's settings read")
{
    RayDenoiserFile f;
    REQUIRE(ParseRayDenoiserFile(MakeNetwork(), f) == "");
    CHECK_FALSE(f.historyLength);
    CHECK_FALSE(f.closestDepth);
    CHECK(f.keepAge[0] == 0.f);
    REQUIRE(ParseRayDenoiserFile(MakeNetwork(R"("memory":0|"memory":0,"closest_depth":true,"keep_age":[2.25,-1.0])"), f) == "");
    CHECK(f.closestDepth);
    CHECK(f.keepAge[0] == doctest::Approx(2.25));
    CHECK(f.keepAge[1] == doctest::Approx(-1.0));
    CHECK_FALSE(f.demod);
    CHECK_FALSE(f.footprint);
    CHECK_FALSE(f.jittered);
    CHECK_FALSE(f.trustShare);
    CHECK_FALSE(f.lightBlend);
    CHECK_FALSE(f.specularHistory);
    CHECK_FALSE(f.blindEstimate);
    CHECK_FALSE(f.crossover);
    CHECK_FALSE(f.rawMean);
    CHECK(f.fullInputChannels == 0);
}

TEST_CASE("RayDenoiser frame: reads, and the comparison measures the gap")
{
    std::vector<uint8_t> b = { 'R', 'D', 'I', 'N' };
    for (uint32_t v : { 1u, 16u, 16u, 2u, 1u })
        Put32(b, v);
    const size_t pixels = 16 * 16;
    std::vector<float> values(pixels * 3);
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = float(i % 7) * 0.1f;
    const size_t at = b.size();
    b.resize(at + values.size() * 4);
    std::memcpy(b.data() + at, values.data(), values.size() * 4);

    RayDenoiserFrame frame;
    REQUIRE(ParseRayDenoiserFrame(b, frame) == "");
    CHECK(frame.width == 16);
    CHECK(frame.inChannels == 2);
    CHECK(frame.output.size() == pixels);
    CHECK(frame.output[3] == doctest::Approx(values[pixels * 2 + 3]));

    b.pop_back();
    CHECK(ParseRayDenoiserFrame(b, frame).find("bytes") != std::string::npos);

    // The engine's output: 16 channels a pixel, the first the reference's plus a little rounding.
    std::vector<float> reference(pixels, 0.5f), engine(pixels * 16, 0.f);
    for (size_t p = 0; p < pixels; ++p)
        engine[p * 16] = 0.5f + (p % 2 ? 0.001f : -0.001f);
    const auto close = CompareRayDenoiserOutputs(reference, 1, engine, 16, uint32_t(pixels), 1);
    CHECK(close.largest == doctest::Approx(0.001).epsilon(0.01));
    CHECK(close.Matches());
    engine[5 * 16] = 2.f;   // (one pixel far off: a transposed weight or a missed bias looks like this, everywhere)
    for (size_t p = 0; p < pixels; ++p)
        engine[p * 16] += 0.2f;
    CHECK_FALSE(CompareRayDenoiserOutputs(reference, 1, engine, 16, uint32_t(pixels), 1).Matches());
}

TEST_CASE("RayDenoiser clip: reads, refuses what doesn't fit, and pictures compare as log light")
{
    auto make = [](uint32_t width, uint32_t height, bool fresh, int frames) {
        const uint32_t pw = (width + 15) / 16 * 16, ph = (height + 15) / 16 * 16;
        const uint64_t inputs = uint64_t(width) * height * 64, net = uint64_t(pw) * ph * 24 * 2, picture = uint64_t(width) * height * 12;
        auto up = [](uint64_t v) { return (v + 255) / 256 * 256; };
        std::string header = "{\"width\":" + std::to_string(width) + ",\"height\":" + std::to_string(height) +
                             ",\"padded_width\":" + std::to_string(pw) + ",\"padded_height\":" + std::to_string(ph) +
                             ",\"input_channels\":24,\"frames\":[";
        uint64_t at = 0;
        for (int f = 0; f < frames; ++f)
        {
            const uint64_t a = at, b = up(a + inputs), c = up(b + net);
            at = c + picture;
            header += std::string(f ? "," : "") + "{\"number\":" + std::to_string(600 + f) + ",\"jitter\":[0.25,-0.125],\"k\":3.5,\"fresh\":" +
                      (f == 0 && fresh ? "true" : "false") + ",\"inputs\":" + std::to_string(a) + ",\"network_input\":" +
                      std::to_string(b) + ",\"picture\":" + std::to_string(c) + "}";
        }
        header += "]}";
        std::vector<uint8_t> b = { 'R', 'D', 'C', 'L' };
        Put32(b, 1);
        Put32(b, uint32_t(header.size()));
        b.insert(b.end(), header.begin(), header.end());
        b.resize((b.size() + 255) / 256 * 256 + at, 0);
        return b;
    };
    RayDenoiserClip clip;
    REQUIRE(ParseRayDenoiserClip(make(40, 20, true, 2), clip) == "");
    CHECK(clip.paddedWidth == 48);
    CHECK(clip.paddedHeight == 32);
    REQUIRE(clip.frames.size() == 2);
    CHECK(clip.frames[0].fresh);
    CHECK_FALSE(clip.frames[1].fresh);
    CHECK(clip.frames[1].number == 601);
    CHECK(clip.frames[1].jitterY == doctest::Approx(-0.125));
    CHECK(clip.frames[0].scale == doctest::Approx(3.5));

    CHECK(ParseRayDenoiserClip(make(40, 20, false, 2), clip).find("first frame") != std::string::npos);
    auto cut = make(40, 20, true, 2);
    cut.resize(cut.size() - 8);
    CHECK(ParseRayDenoiserClip(cut, clip).find("outside the file") != std::string::npos);

    // Pictures: a bright pixel off by 1% counts like a dark one off by 1%.
    const float reference[6] = { 1000.f, 1000.f, 1000.f, 0.01f, 0.01f, 0.01f };
    float engine[8] = { 1010.f, 1010.f, 1010.f, 1.f, 0.0101f, 0.0101f, 0.0101f, 1.f };
    const auto close = CompareRayDenoiserPictures(reference, engine, 4, 2);
    CHECK(close.largest < 0.011);
    CHECK(close.Matches());
    engine[0] = 2000.f;
    CHECK(CompareRayDenoiserPictures(reference, engine, 4, 2).largest > 0.6);
}

TEST_CASE("RayDenoiser files: the network the engine ships (assets/raydenoiser) reads as net8rq, with its own keep")
{
    // (Copied beside the program by the build and packed with it: src/CMakeLists.txt, cmake/Packaging.cmake.)
    const std::filesystem::path path = std::filesystem::path(RAY_SOURCE_DIR) / "assets" / "raydenoiser" / "raydenoiser.rdnn";
    REQUIRE(std::filesystem::exists(path));
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    RayDenoiserFile file;
    CHECK(ParseRayDenoiserFile(bytes, file).empty());
    // (net8rq since 2026-12-14: its learned keep handles moving shadows far better than net9rq's count rule, the author.)
    CHECK(file.source == "net8rq");
    CHECK(!file.countKeep);
    CHECK(file.blend);
    CHECK(file.lightBlend);
}
