// Translates GTK's own shaders (gsk/gpu/shaders/*.glsl) to WGSL.
//
//   node shaders.mjs <gtk source> <output.json>
//
// GLSL -> SPIR-V (glslang) -> WGSL (naga). GTK's Vulkan build passes the
// shader variants as specialization constants, which naga does not read. Here
// they go through as a uniform block, and the text of the result is changed to
// WGSL's `override` constants: the pipeline is still compiled for its variant.
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { hash } from './gl.mjs';

const [gtk, out] = process.argv.slice(2);
const dir = path.join(gtk, 'gsk/gpu/shaders');
const require = createRequire(import.meta.url);
const glslang = require('@webgpu/glslang/dist/node-devel/glslang.js')();
const naga = process.env.NAGA || 'naga';
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'gsk-'));

// What common-vulkan.glsl does, with what WebGPU has: a uniform buffer in place
// of push constants, separate textures and samplers, no transparent border.
const common = `#include "enums.glsl"
layout(set = 0, binding = 0, std140) uniform PushConstants { mat4 mvp; mat3x4 clip; vec2 scale; } push;
layout(set = 3, binding = 0, std140) uniform WebVariant { uint web_flags, web_color_states, web_variation, web_border_bits; float web_flip; } variant;
#define GSK_FLAGS variant.web_flags
#define GSK_COLOR_STATES variant.web_color_states
#define GSK_VARIATION variant.web_variation
#define WEB_BORDER variant.web_border_bits
#define WEB_FLIP variant.web_flip
#define GSK_GLOBAL_MVP push.mvp
#define GSK_GLOBAL_CLIP push.clip
#define GSK_GLOBAL_CLIP_RECT push.clip[0]
#define GSK_GLOBAL_SCALE push.scale
#define GSK_VERTEX_INDEX gl_VertexIndex
#ifdef GSK_VERTEX_SHADER
#define IN(_loc) layout(location = _loc) in
#define PASS(_loc) layout(location = _loc) out
#define PASS_FLAT(_loc) layout(location = _loc) flat out
#endif
#ifdef GSK_FRAGMENT_SHADER
#define PASS(_loc) layout(location = _loc) in
#define PASS_FLAT(_loc) layout(location = _loc) flat in
layout(location = 0) out vec4 out_color;
void gsk_set_output_color (vec4 color) { out_color = color; }
// GL_CLAMP_TO_BORDER with a transparent border, linear filtering
float web_border (vec2 size, vec2 uv)
{
  vec2 p = uv * size;
  vec2 c = clamp (p + 0.5, 0.0, 1.0) * clamp (size - p + 0.5, 0.0, 1.0);
  return c.x * c.y;
}
#if GSK_N_TEXTURES > 0
layout(set = 1, binding = 0) uniform texture2D GSK_TEXTURE0;
layout(set = 1, binding = 1) uniform sampler web_sampler0;
vec4 web_texture0 (vec2 uv)
{
  vec4 c = texture (sampler2D (GSK_TEXTURE0, web_sampler0), uv);
  if ((WEB_BORDER & 1u) != 0u) c *= web_border (vec2 (textureSize (GSK_TEXTURE0, 0)), uv);
  return c;
}
#endif
#if GSK_N_TEXTURES > 1
layout(set = 2, binding = 0) uniform texture2D GSK_TEXTURE1;
layout(set = 2, binding = 1) uniform sampler web_sampler1;
vec4 web_texture1 (vec2 uv)
{
  vec4 c = texture (sampler2D (GSK_TEXTURE1, web_sampler1), uv);
  if ((WEB_BORDER & 2u) != 0u) c *= web_border (vec2 (textureSize (GSK_TEXTURE1, 0)), uv);
  return c;
}
#endif
#endif
`;

function load(name, seen) {
  if (seen.has(name)) return '';
  seen.add(name);
  const text = name === 'common-vulkan.glsl' ? common : fs.readFileSync(path.join(dir, name), 'utf8');
  return text.replace(/^#include "(.*)"$/gm, (_, f) => load(f, seen));
}

// WGSL takes only scalars and vectors into and out of a shader. Structs and
// matrices go as their vectors, copied from and to a variable with the name and
// type GTK gave it.
const column = i => v => `${v}[${i}]`, field = f => v => `${v}.${f}`;
const composites = {
  Rect: ['vec4', field('bounds')],
  RoundedRect: ['vec4', field('bounds'), field('corner_widths'), field('corner_heights')],
  mat4: ['vec4', column(0), column(1), column(2), column(3)],
  mat3x4: ['vec4', column(0), column(1), column(2)],
  mat3: ['vec3', column(0), column(1), column(2)],
};
function flatten(body, stage) {
  let input = '', output = '';
  body = body.replace(/^(IN|PASS|PASS_FLAT)\((\d+)\) (\w+) (\w+);$/gm, (line, io, loc, type, name) => {
    if (!composites[type] || (io === 'IN' && stage === 'fragment')) return line;
    const [vector, ...parts] = composites[type];
    let decl = `${type} ${name};`;
    parts.forEach((part, i) => {
      decl += `\n${io}(${+loc + i}) ${vector} web_${name}${i};`;
      if (io === 'IN' || stage === 'fragment') input += `  ${part(name)} = web_${name}${i};\n`;
      else output += `  web_${name}${i} = ${part(name)};\n`;
    });
    return decl;
  });
  // main() stands before the declarations, so the copying goes at the end
  const main = stage === 'vertex' ? /^main \(void\)\n\{\n(  vec2 pos;\n\n)(  run \(pos\);\n)/m : /^main \(void\)\n\{\n()(  if \(GSK_SHADER_CLIP[^}]*)/m;
  if (!main.test(body)) throw new Error('main() has changed');
  return body.replace(main, (_, vars, run) =>
    `web_input (void);\nvoid web_output (void);\nvoid\nmain (void)\n{\n${vars}  web_input ();\n${run}${stage === 'vertex' ? '  web_output ();\n' : ''}`) +
    `\nvoid web_input (void)\n{\n${input}}\nvoid web_output (void)\n{\n${output}}\n`;
}

function overrides(wgsl, where) {
  const block = /@group\(3\) @binding\(0\)\s*var<uniform> (\w+): (\w+);\n/.exec(wgsl);
  const types = { web_flags: 'u32', web_color_states: 'u32', web_variation: 'u32', web_border_bits: 'u32', web_flip: 'f32' };
  let used = '';
  if (block) {
    wgsl = wgsl.replace(block[0], '').replace(new RegExp(`\\b${block[1]}\\.(\\w+)`, 'g'), '$1');
    if (new RegExp(`\\b${block[1]}\\b`).test(wgsl)) throw new Error(`${where}: variant used as a whole`);
    wgsl = wgsl.replace(new RegExp(`struct ${block[2]} \\{[^}]*\\}\\n`), '');
    for (const [n, t] of Object.entries(types)) if (new RegExp(`\\b${n}\\b`).test(wgsl)) used += `override ${n}: ${t};\n`;
  }
  return 'diagnostic(off, derivative_uniformity);\n' + used + wgsl;
}

const shaders = {};
for (const file of fs.readdirSync(dir).filter(f => /^gskgpu.*\.glsl$/.test(f)).sort()) {
  const name = file.replace('.glsl', '');
  const body = load(file, new Set())
    .replace(/\btexture \(GSK_TEXTURE([01]),/g, 'web_texture$1 (')
    .replace(/sampler2D tex\b/g, 'texture2D tex')
    .replace(/gl_Position = GSK_GLOBAL_MVP \* vec4 \(pos, 0\.0, 1\.0\);/, '$&\n  gl_Position.y *= WEB_FLIP;');
  if (!body.includes('WEB_FLIP;')) throw new Error(`${name}: gsk_set_position() has changed`);
  // the vertex layout: the same IN() lines GTK makes its C structs from
  const attributes = [];
  let stride = 0;
  for (const [, loc, type] of body.matchAll(/^IN\((\d+)\) (\w+) \w+;$/gm)) {
    const [format, size, n] = { float: ['float32', 4, 1], int: ['sint32', 4, 1], uint: ['uint32', 4, 1],
      uvec2: ['uint32x2', 8, 1], vec2: ['float32x2', 8, 1], vec3: ['float32x3', 12, 1], vec4: ['float32x4', 16, 1],
      mat3x4: ['float32x4', 16, 3], mat4: ['float32x4', 16, 4] }[type];
    for (let i = 0; i < n; i++, stride += size)
      attributes.push({ shaderLocation: +loc + i, offset: stride, format });
  }
  // gl.mjs knows a shader by the text GSK loads, so it notices when these are out of date
  const text = execFileSync('python3', [path.join(dir, 'process-glsl-includes.py'), path.join(dir, file)], { encoding: 'utf8' });
  const result = { name, textures: +/#define GSK_N_TEXTURES (\d)/.exec(body)[1], stride, attributes };
  for (const stage of ['vertex', 'fragment']) {
    const src = `#version 450\n#extension GL_EXT_samplerless_texture_functions : require\n#define VULKAN 100\n` +
      `#define GSK_${stage.toUpperCase()}_SHADER 1\n${flatten(body, stage)}`;
    let spirv;
    try { spirv = glslang.compileGLSL(src, stage, false, '1.0'); }
    catch (e) { fs.writeFileSync('/dev/stderr', `${name} ${stage}: ${e.message}\n`); process.exit(1); }
    const spv = path.join(tmp, `${name}.${stage}.spv`), wgsl = spv.replace('.spv', '.wgsl');
    fs.writeFileSync(spv, Buffer.from(spirv.buffer, spirv.byteOffset, spirv.byteLength));
    execFileSync(naga, ['--keep-coordinate-space', spv, wgsl], { stdio: ['ignore', 'ignore', 'inherit'] });
    result[stage] = overrides(fs.readFileSync(wgsl, 'utf8'), `${name} ${stage}`);
  }
  shaders[hash(text)] = result;
}
fs.rmSync(tmp, { recursive: true });
fs.writeFileSync(out, JSON.stringify(shaders));
console.log(`${Object.keys(shaders).length} shaders, ${fs.statSync(out).size} bytes`);
