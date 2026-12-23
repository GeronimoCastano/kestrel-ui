#!/usr/bin/env python3
"""Build the Vulkan shader blobs from the renderer's shared Metal fragment logic.

This translates only the fixed shader constructs owned by this project. It is
not a general MSL compiler. Normal app builds consume the committed SPIR-V;
--check verifies its source fingerprint without requiring the shader toolchain.
"""
from __future__ import annotations

import argparse
import ast
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'engine/src/gpu/shaders'
FIELDS = [('vec2', 'local'), ('vec2', 'size'), ('vec4', 'color'), ('vec4', 'color2'),
          ('vec4', 'radii'), ('vec4', 'border'), ('vec4', 'uv'), ('vec4', 'params'),
          ('vec4', 'points0'), ('vec4', 'points1'), ('vec4', 'xform'), ('vec2', 'screen_pos'),
          ('vec4', 'mask0'), ('vec4', 'mask1')]


# A screen position is already divided through, so the rasteriser must interpolate it across the
# screen. Perspective correction would divide it twice.
FLAT = {'screen_pos'}


def varying(direction, index, kind, name):
    flat = 'noperspective ' if name in FLAT else ''
    return f'layout(location={index}) {flat}{direction} {kind} f_{name};\n'


def sources():
    text = (ROOT / 'engine/src/gpu/device.c').read_text()
    def metal(name):
        block = text.split(f'static const char *{name} =', 1)[1].split('\nstatic ', 1)[0]
        return ''.join(ast.literal_eval(line.strip().rstrip(';')) for line in block.splitlines()
                       if line.lstrip().startswith('"'))
    msl = metal('kFragmentMSL')
    helper, entry = msl[msl.index('float sdRoundBox'):].split('fragment float4 fmain(', 1)
    body = entry[entry.index('{') + 1:entry.rindex('}')]
    def glsl(value):
        # The clip chain is a fragment uniform block (SDL: set 3, binding 0).
        value = re.sub(r'struct ClipChain \{(.*?)\};',
                       r'layout(std140, set=3, binding=0) uniform ClipChain {\1} clips;', value, flags=re.S)
        value = re.sub(r',\s*constant ClipChain &clips', '', value)
        value = re.sub(r',\s*clips\)', ')', value)
        value = re.sub(r'struct SvgParams \{(.*?)\};',
                       r'layout(std140, set=3, binding=1) uniform SvgParams {\1} svg;', value, flags=re.S)
        value = re.sub(r',\s*constant SvgParams &svg', '', value)
        value = re.sub(r',\s*texture2d<float> atlas,\s*sampler samp(?:,\s*texture2d<float> backdrop,\s*sampler backdropSamp)?', '', value)
        value = re.sub(r',\s*atlas,\s*samp(?:,\s*backdrop,\s*backdropSamp)?(?:,\s*svg)?\)', ')', value)
        value = re.sub(r'atlas\.sample\(samp, ([^)]+)\)', r'texture(atlas, \1)', value)
        value = re.sub(r'backdrop\.sample\(backdropSamp, ([^)]+)\)', r'texture(backdrop, \1)', value)
        value = re.sub(r'\bin\.', 'v.', value)
        # Helpers that take the fragment input: `VOut in` becomes `Varyings v`.
        value = re.sub(r'\bVOut in\b', 'Varyings v', value)
        value = re.sub(r'\bin(?=\s*[,)])', 'v', value)
        value = value.replace('discard_fragment()', 'discard')
        value = value.replace('atan2(', 'atan(')
        # Reversed smoothstep edges are undefined in GLSL.
        value = value.replace('smoothstep(1.0, -1.0, d)', '(1.0 - smoothstep(-1.0, 1.0, d))')
        value = value.replace('smoothstep(1.0, -1.0, dist)', '(1.0 - smoothstep(-1.0, 1.0, dist))')
        for before, after in [('float2','vec2'), ('float3','vec3'), ('float4','vec4'),
                              ('dfdx','dFdx'), ('dfdy','dFdy')]:
            value = re.sub(r'\b' + before + r'\b', after, value)
        value = re.sub(r'float (\w+)\[(\d+)\] = \{([^}]+)\}',
                       r'float \1[\2] = float[\2](\3)', value)
        return value
    inputs = ['rect', 'color', 'radii', 'border', 'uv', 'params', 'color2', 'points0', 'points1', 'xform',
          'mask0', 'mask1', 'xform2']
    vertex = '#version 450\n' + ''.join(f'layout(location={i}) in vec4 a_{name};\n' for i,name in enumerate(inputs))
    vertex += ''.join(varying('out', i, kind, name) for i,(kind,name) in enumerate(FIELDS))
    vertex_msl = metal('kVertexMSL').split('constant float4 &view [[buffer(0)]]) {', 1)[1]
    vertex_body = glsl(vertex_msl[:vertex_msl.rindex('}')])
    vertex_body = re.sub(r'vec2 corners\[6\] = \{(.*?)\};',
                         r'const vec2 corners[6] = vec2[](\1);', vertex_body, flags=re.S)
    vertex_body = vertex_body.replace('corners[vid]', 'corners[gl_VertexIndex]')
    vertex_body = vertex_body.replace('VOut out;', '').replace('return out;', '')
    vertex_body = vertex_body.replace('out.position', 'gl_Position')
    vertex_body = vertex_body.replace('out.', 'f_').replace('inst.', 'a_')
    vertex_body = re.sub(r'\bview\.', 'u.view.', vertex_body)
    # SDL supplies a negative Vulkan viewport height, matching Metal clip Y.
    vertex += 'layout(set=1, binding=0) uniform View { vec4 view; } u;\nvoid main() {\n'
    vertex += vertex_body + '}\n'
    fragment = '#version 450\n' + ''.join(varying('in', i, kind, name) for i,(kind,name) in enumerate(FIELDS))
    fragment += 'layout(set=2, binding=0) uniform sampler2D atlas;\nlayout(set=2, binding=1) uniform sampler2D backdrop;\nlayout(location=0) out vec4 outputColor;\n'
    fragment += 'struct Varyings {\n' + ''.join(f'    {kind} {name};\n' for kind,name in FIELDS) + '};\n'
    fragment += glsl(helper) + 'vec4 shade(Varyings v) {\n' + glsl(body) + '}\nvoid main() {\n'
    fragment += '    Varyings v = Varyings(' + ', '.join('f_'+name for _,name in FIELDS) + ');\n'
    fragment += '    outputColor = shade(v);\n}\n'
    return tuple('\n'.join(line.rstrip() for line in source.splitlines()) + '\n'
                 for source in (vertex, fragment))


def fingerprint(vertex, fragment):
    return hashlib.sha256((vertex + '\0' + fragment).encode()).hexdigest()


def check():
    vertex, fragment = sources()
    header = OUT / 'quad_spirv.h'
    try:
        data = header.read_text()
        if (f'// source_sha256: {fingerprint(vertex, fragment)}' not in data
                or (OUT / 'quad.vert').read_text() != vertex
                or (OUT / 'quad.frag').read_text() != fragment):
            return False
        for name in ('kVertexSPIRV', 'kFragmentSPIRV'):
            body = data.split(f'static const uint32_t {name}[] = {{', 1)[1].split('};', 1)[0]
            words = [int(value, 16) for value in re.findall(r'0x([0-9a-f]{8})u', body)]
            binary = struct.pack('<' + 'I' * len(words), *words)
            if not words or words[0] != 0x07230203:
                return False
            if f'// {name}_sha256: {hashlib.sha256(binary).hexdigest()}' not in data:
                return False
        return True
    except (OSError, IndexError):
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--compiler', default='glslc')
    args = parser.parse_args()
    if args.check:
        if not check():
            print('Vulkan shaders are stale; run python3 tools/compile_shaders.py')
            return 1
        print('Vulkan shader source fingerprint matches')
        return 0
    vertex, fragment = sources()
    OUT.mkdir(parents=True, exist_ok=True)
    version = subprocess.check_output([args.compiler, '--version'], text=True).splitlines()[0]
    lines = ['/* Generated by tools/compile_shaders.py. Do not edit. */',
             f'// compiler: {version}', f'// source_sha256: {fingerprint(vertex, fragment)}',
             '#ifndef KUI_QUAD_SPIRV_H', '#define KUI_QUAD_SPIRV_H', '#include <stdint.h>']
    with tempfile.TemporaryDirectory() as temporary:
        for stage, source, name in [('vert', vertex, 'kVertexSPIRV'), ('frag', fragment, 'kFragmentSPIRV')]:
            path = OUT / ('quad.' + stage)
            path.write_text(source)
            binary = Path(temporary) / (stage + '.spv')
            subprocess.run([args.compiler, '--target-env=vulkan1.0', '-O', str(path), '-o', str(binary)], check=True)
            data = binary.read_bytes()
            words = struct.unpack('<' + 'I' * (len(data) // 4), data)
            lines.append(f'// {name}_sha256: {hashlib.sha256(data).hexdigest()}')
            lines.append(f'static const uint32_t {name}[] = {{')
            lines += ['    ' + ', '.join(f'0x{v:08x}u' for v in words[i:i+8]) + ',' for i in range(0,len(words),8)]
            lines.append('};')
    lines += ['#endif', '']
    (OUT / 'quad_spirv.h').write_text('\n'.join(lines))
    print('Wrote Vulkan SPIR-V and source fingerprint')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
