// RayEngine - the reference page (docs/reference.html): the user docs (the editor, code, assets,
// shaders), the public headers' API, every engine component's fields and the shader functions
// (every one the library shaders call or the shaders guide names), in one HTML file with a
// table of contents, for reading in a browser and for the editor's Help menu. Built from the
// Markdown files, the headers and the components' definitions, so it says what they say; the test
// `tests/ReferencePageTests.cpp` checks the committed copy is current (RAY_UPDATE_GENERATED=1
// rewrites it), and the package installs it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // The page, from the repository at `source`. `problems`: what doesn't fit (a link to a part of
    // the page that isn't there, an engine component without a description).
    std::string BuildReferencePage(const std::filesystem::path& source, std::vector<std::string>& problems);

    // A heading's anchor as GitHub makes it (and the guides' links use): lower case, spaces as
    // dashes, punctuation other than dashes and underscores dropped.
    std::string HeadingAnchor(const std::string& text);
}
