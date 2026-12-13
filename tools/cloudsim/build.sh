#!/bin/sh
# Builds tools/cloudsim (Linux, from the repository root): the shader turned into C++, then the
# preview. Writes ./cloudsim.
set -e
GEN=${CLOUDSIM_GEN:-build-cloudsim}
python3 tools/cloudsim/extract.py "$GEN"
g++ -O2 -std=c++20 -pthread -Ishaders -Isrc -I"$GEN" -Iexternal/donut/include -Iexternal/donut/thirdparty/stb \
    tools/cloudsim/cloudsim.cpp src/assets/ShaderHeader.cpp src/project/Guid.cpp -o cloudsim
