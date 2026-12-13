// RayEngine - test program entry point.
// Copyright (c) 2026 RayEngine contributors.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <donut/core/log.h>

#include "project/AssetDatabase.h"

int main(int argc, char** argv)
{
    // Some tests feed in bad input on purpose, which makes the engine log errors. On Windows,
    // Donut shows errors in pop-up boxes that wait for a click; tests must run unattended, so
    // engine log messages are discarded here and only doctest's results are printed.
    donut::log::SetCallback([](donut::log::Severity, const char*) {});

    ray::SetEngineAssetsFolder(std::filesystem::path(RAY_SOURCE_DIR) / "assets");   // (the engine's cube and sphere)

    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}
