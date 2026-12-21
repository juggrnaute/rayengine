#!/usr/bin/env python3
"""Compiles FSR 3.1's Vulkan shaders and packs them for the Linux library (src/fsr): run by hand when AMD's version changes.

AMD's SDK does this with a Windows program (FidelityFX_SC.exe). This takes the same steps from the SDK's own build files
(CMakeCompileFSR3UpscalerShaders.txt, CMakeCompileShaders.txt, CMakeShadersFSR3Upscaler.txt): every pass with every
combination of its options, compiled by glslangValidator (Debian and Ubuntu: glslang-tools), and the list of what each reads
and writes. On Vulkan AMD's 64-lane variants are compiled exactly as the plain ones, so they share one table.

  tools/fsr/pack_shaders.py <FidelityFX SDK v1.1.4 folder>

Writes src/fsr/Shaders.bin (the compiled shaders, each once) and src/fsr/ShaderTables.generated.h.
"""
import hashlib, itertools, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

SDK = os.path.join(sys.argv[1], 'sdk')
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'fsr')
P = 'FFX_FSR3UPSCALER_OPTION_'
# (In the order of the bits of a variant's number.)
OPTIONS = [P + x for x in ('REPROJECT_USE_LANCZOS_TYPE', 'HDR_COLOR_INPUT', 'LOW_RESOLUTION_MOTION_VECTORS',
                           'JITTERED_MOTION_VECTORS', 'INVERTED_DEPTH', 'APPLY_SHARPENING')]
FIXED = ['-DFFX_GPU=1', '-DFFX_GLSL=1', f'-D{P}UPSAMPLE_SAMPLERS_USE_DATA_HALF=0', f'-D{P}ACCUMULATE_SAMPLERS_USE_DATA_HALF=0',
         f'-D{P}REPROJECT_SAMPLERS_USE_DATA_HALF=1', f'-D{P}POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0',
         f'-D{P}UPSAMPLE_USE_LANCZOS_TYPE=2']
GPU = SDK + '/include/FidelityFX/gpu'
KINDS = (('constantBuffer', 'ConstantBuffers'), ('srvTexture', 'SRVTextures'), ('uavTexture', 'UAVTextures'),
         ('srvBuffer', 'SRVBuffers'), ('uavBuffer', 'UAVBuffers'), ('sampler', 'Samplers'),
         ('rtAccelerationStructure', 'RTAccelerationStructures'))


def reflect(spirv):
    """What a compiled shader reads and writes: [(name, binding, count, set)] of each kind."""
    w = struct.unpack('<%dI' % (len(spirv) // 4), spirv)
    name, binding, dset, types, constants, variables = {}, {}, {}, {}, {}, []
    i = 5
    while i < len(w):
        n, op = w[i] >> 16, w[i] & 0xffff
        a = w[i + 1:i + n]
        if op == 5:                                # OpName
            name[a[0]] = struct.pack('<%dI' % (n - 2), *a[1:]).split(b'\0')[0].decode()
        elif op == 71 and a[1] == 33:              # OpDecorate Binding
            binding[a[0]] = a[2]
        elif op == 71 and a[1] == 34:              # OpDecorate DescriptorSet
            dset[a[0]] = a[2]
        elif 19 <= op <= 32:                       # the types
            types[a[0]] = (op, a[1:])
        elif op == 43:                             # OpConstant
            constants[a[1]] = a[2]
        elif op == 59:                             # OpVariable
            variables.append((a[0], a[1], a[2]))
        i += n
    found = {k: [] for k, _ in KINDS}
    for pointer, variable, storage in variables:
        if variable not in binding:
            continue
        kind_id = types[pointer][1][1]
        kind, count = types[kind_id], 1
        if kind[0] == 28:                          # an array of them
            count, kind_id = constants[kind[1][1]], kind[1][0]
            kind = types[kind_id]
        if kind[0] == 25:                          # OpTypeImage (sampled 2: written)
            k = 'uavTexture' if kind[1][5] == 2 else 'srvTexture'
        elif kind[0] == 26:
            k = 'sampler'
        elif kind[0] == 30:                        # OpTypeStruct (storage class 12: StorageBuffer)
            k = 'uavBuffer' if storage == 12 else 'constantBuffer'
        else:
            raise Exception(f'unexpected type {kind}')
        found[k].append((name.get(variable) or name.get(kind_id, ''), binding[variable], count, dset.get(variable, 0)))
    return {k: sorted(v, key=lambda x: (x[3], x[1])) for k, v in found.items()}


def main():
    folder = SDK + '/src/backends/vk/shaders/fsr3upscaler/'
    passes = sorted(f[:-5] for f in os.listdir(folder) if f.endswith('.glsl'))
    with tempfile.TemporaryDirectory() as temp:
        def build(job):
            shader, half, key = job
            out = f'{temp}/{shader}_{half}_{key}.spv'
            subprocess.run(['glslangValidator', '-e', 'CS', '--target-env', 'vulkan1.2', '-S', 'comp', '-Os', *FIXED,
                            *[f'-D{o}={key >> bit & 1}' for bit, o in enumerate(OPTIONS)], f'-DFFX_HALF={half}',
                            f'-I{GPU}', f'-I{GPU}/fsr3upscaler', '-o', out, folder + shader + '.glsl'],
                           check=True, stdout=subprocess.DEVNULL)
            return job, open(out, 'rb').read()
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            built = dict(pool.map(build, itertools.product(passes, (0, 1), range(1 << len(OPTIONS)))))

    pack, places, lists = b'', {}, {}
    h = ['// Made by tools/fsr/pack_shaders.py: FSR 3.1\'s compiled Vulkan shaders (Shaders.bin) as AMD\'s SDK looks them up.',
         '// From the AMD FidelityFX SDK v1.1.4, Copyright (C) 2024 Advanced Micro Devices, Inc., MIT (licenses/FidelityFX-SDK-LICENSE.txt).',
         '#pragma once', '#include <stdint.h>', '', 'extern "C" const unsigned char ray_fsr_shaders[];', '']

    def listed(values, text):   # each list once, shared by the shaders that have the same
        kind = 'const char*' if text else 'const uint32_t'
        body = ', '.join(f'"{v}"' if text else str(v) for v in values)
        if (kind, body) not in lists:
            lists[kind, body] = f'kList{len(lists)}'
            h.append(f'static {kind} {lists[kind, body]}[] = {{ {body} }};')
        return lists[kind, body]

    tables = []
    for shader, half in itertools.product(passes, (0, 1)):
        order, index = [], []
        for key in range(1 << len(OPTIONS)):
            spirv = built[shader, half, key]
            digest = hashlib.sha256(spirv).digest()
            if digest not in places:
                places[digest] = len(pack)
                pack += spirv
            if digest not in order:
                order.append(digest)
                row = [str(len(spirv)), f'ray_fsr_shaders + {places[digest]}']
                for values in reflect(spirv).values():
                    row += [str(len(values))] + ([listed([v[0] for v in values], True)] +
                                                 [listed([v[i] for v in values], False) for i in (1, 2, 3)] if values else ['nullptr'] * 4)
                tables.append((shader, half, '    { ' + ', '.join(row) + ' },'))
            index.append(order.index(digest))
        tables.append((shader, half, index))

    h += ['', 'union RayFsrKey', '{', '    struct', '    {'] + [f'        uint32_t {o} : 1;' for o in OPTIONS] + ['    };', '    uint32_t index;', '};',
          '', 'struct RayFsrShader', '{', '    uint32_t blobSize;', '    const unsigned char* blobData;']
    for k, count in KINDS:
        h += [f'    uint32_t num{count};', f'    const char** {k}Names;'] + [f'    const uint32_t* {k}{x};' for x in ('Bindings', 'Counts', 'Spaces')]
    h += ['};', '']
    for shader, half in itertools.product(passes, (0, 1)):
        name = shader + ('_16bit' if half else '')
        mine = [t for s, f, t in tables if (s, f) == (shader, half)]
        h += [f'static const RayFsrShader g_{name}_PermutationInfo[] = {{', *mine[:-1], '};',
              f'static const uint32_t g_{name}_IndirectionTable[] = {{ {", ".join(map(str, mine[-1]))} }};']
        wide = shader + '_wave64' + ('_16bit' if half else '')
        h += [f'#define g_{wide}_{x} g_{name}_{x}' for x in ('PermutationInfo', 'IndirectionTable')]
        h += [f'typedef RayFsrKey {n}_PermutationKey;' for n in (name, wide)]
    open(os.path.join(OUT, 'Shaders.bin'), 'wb').write(pack)
    open(os.path.join(OUT, 'ShaderTables.generated.h'), 'w').write('\n'.join(h) + '\n')
    print(f'{len(built)} variants, {len(places)} different, {len(pack)} bytes')


main()
