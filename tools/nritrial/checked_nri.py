#!/usr/bin/env python3
"""Makes build-nritrial/checked/libNRI.dylib: NRI whose do-nothing device runs NRI's own checks, so a test's --dry-run
finds wrong NRI calls without touching the GPU. Stock NRI turns its checks off for that device, and the device forgets
what it created, which the checks need. Patched copies of two files go in the build folder; NRI itself isn't changed.

Usage: tools/nritrial/checked_nri.py [the engine's Mac build folder]     (after build.sh, and again after rebuilding NRI)
Then:  DYLD_LIBRARY_PATH=build-nritrial/checked:/usr/local/lib build-nritrial/nvrhi-tables --dry-run build-nritrial
"""
import pathlib
import re
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parents[2]
build = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root.parent / "build-mac").resolve()
nri = root / "external/nri"
out = root / "build-nritrial/checked"
out.mkdir(parents=True, exist_ok=True)
library = "external/nri"


def patched(source, changes):
    text = (nri / source).read_text()
    for old, new in changes:
        text, count = re.subn(old, new, text)
        if count != 1:
            sys.exit(f"{source} has changed: found {old!r} {count} times")
    path = out / pathlib.Path(source).name
    path.write_text(text)
    return path


def compiled(source, changes):
    path = patched(source, changes)
    command = next(line for line in commands if line.endswith(source))
    old_object = re.search(r" -o (\S+)", command).group(1)
    new_object = path.with_suffix(".o")
    command = command.replace(old_object, str(new_object)).replace(f"-c {nri / source}", f"-I{(nri / source).parent} -c {path}")
    subprocess.run(command, shell=True, check=True, cwd=build)
    return old_object, str(new_object)


commands = subprocess.run(["ninja", "-t", "commands", f"{library}/libNRI.dylib"],
                          cwd=build, check=True, capture_output=True, text=True).stdout.splitlines()
creation = compiled("Source/Creation/Creation.cpp", [
    (r"enableNRIValidation && deviceCreationDesc\.graphicsAPI != GraphicsAPI::NONE", "enableNRIValidation")])

changes = []
for kind in ("Buffer", "Texture"):  # what it's given back is a copy of its description
    changes += [
        (rf"const {kind}&\) {{\n    static const {kind}Desc",
         rf"const {kind}& object) {{\n    if ((uintptr_t)&object > 4096)\n        return *(const {kind}Desc*)&object;\n    static const {kind}Desc"),
        (rf"float, const {kind}Desc&, {kind}\*& (\w+)\) {{\n    \w+ = DummyObject<{kind}>\(\);",
         rf"float, const {kind}Desc& desc, {kind}*& \1) {{\n    \1 = ({kind}*)new {kind}Desc(desc);")]
for name, value in (("GetAccelerationStructureUpdateScratchBufferSize", 1024), ("GetAccelerationStructureBuildScratchBufferSize", 1024),
                    ("GetAccelerationStructureHandle", 4096)):
    changes.append((rf"({name}\(const AccelerationStructure&\) {{\n    return )\d+;", rf"\g<1>{value};"))
for name, value in (("uploadBufferTextureRow", 256), ("uploadBufferTextureSlice", 256), ("bufferShaderResourceOffset", 16),
                    ("constantBufferOffset", 4), ("shaderBindingTableOffset", 64)):  # the Metal device's
    changes.append((rf"memoryAlignment\.{name} = 1;", f"memoryAlignment.{name} = {value};"))
nothing = compiled("Source/NONE/ImplNONE.cpp", changes)

link = commands[-1].split(" && cd ")[0].removeprefix(": && ")
link = link.replace(f"-o {library}/libNRI.dylib", f"-o {out / 'libNRI.dylib'}")
link = link.replace(creation[0], creation[1]).replace(f"{library}/libNRI_NONE.a", nothing[1])
subprocess.run(link, shell=True, check=True, cwd=build)
print(f"Built {out / 'libNRI.dylib'}")
