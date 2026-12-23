// The part of OpenGL 3.3 that GTK's renderer (GSK) uses, done with WebGPU.
//
// GSK is unchanged and thinks it talks to OpenGL; epoxy.c passes its calls on
// to the methods with the same names here. The shaders are GTK's own,
// translated by shaders.mjs. Commands are recorded in one encoder, which is
// submitted when a frame is done or when something it uses is about to change.

export function hash(text) {
  let h = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 0x01000193) >>> 0;
  return h.toString(16);
}

const ARRAY_BUFFER = 0x8892, UNIFORM_BUFFER = 0x8a11;
const FRAMEBUFFER = 0x8d40, READ_FRAMEBUFFER = 0x8ca8;
const BLEND = 0xbe2, SCISSOR_TEST = 0xc11;
const RED = 0x1903, GREEN = 0x1904, BLUE = 0x1905, ALPHA = 0x1906, RG = 0x8227, RGB = 0x1907, BGR = 0x80e0, RGBA = 0x1908, BGRA = 0x80e1;
const UBYTE = 0x1401, USHORT = 0x1403, FLOAT = 0x1406, HALF = 0x140b, U8888 = 0x8035, U8888_REV = 0x8367;
const LINEAR = 0x2601, REPEAT = 0x2901, CLAMP_TO_BORDER = 0x812d;
const channels = { [RED]: 1, [RG]: 2, [RGB]: 3, [BGR]: 3, [RGBA]: 4, [BGRA]: 4 };
const srgb = new Set([0x8c41, 0x8c43]);
const factors = { 0: 'zero', 1: 'one', 0x303: 'one-minus-src-alpha' };
const UNIFORMS = 65536, SLOT = 256;

const helper = `
struct Rects { target_: vec4f, source: vec4f }
@group(0) @binding(0) var<uniform> r: Rects;
@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var s: sampler;
struct V { @builtin(position) p: vec4f, @location(0) uv: vec2f }
@vertex fn v(@builtin(vertex_index) i: u32) -> V {
  let c = vec2f(f32(i & 1u), f32(i >> 1u));
  return V(vec4f(mix(r.target_.xy, r.target_.zw, c), 0, 1), mix(r.source.xy, r.source.zw, c));
}
@fragment fn blit(@location(0) uv: vec2f) -> @location(0) vec4f { return textureSample(t, s, uv); }
@vertex fn full(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(f32(i & 1u) * 4 - 1, f32(i >> 1u) * 4 - 1, 0, 1);
}
@fragment fn white() -> @location(0) vec4f { return vec4f(1); }`;

function halfFloat(v) {
  if (v !== v) return 0x7e00;
  const sign = v < 0 || Object.is(v, -0) ? 0x8000 : 0; v = Math.abs(v);
  if (v >= 65520) return sign | 0x7c00;
  if (v < 6.103515625e-5) return sign | Math.round(v * 16777216);
  const e = Math.min(15, Math.floor(Math.log2(v))), m = Math.round((v / 2 ** e - 1) * 1024);
  return sign | (((e + 15) << 10) + m);
}
function fromHalf(h) {
  const s = h & 0x8000 ? -1 : 1, e = (h >> 10) & 31, m = h & 1023;
  return e === 0 ? s * m / 16777216 : e === 31 ? (m ? NaN : s * Infinity) : s * 2 ** (e - 15) * (1 + m / 1024);
}

export class GL {
  // module: the Emscripten module, for its memory; surface(id): the canvas of a GdkSurface
  constructor(device, shaders, module, surface) {
    Object.assign(this, { device, shaders, module, surface });
    this.queue = device.queue;
    this.screenFormat = navigator.gpu.getPreferredCanvasFormat();
    this.last = 0;
    this.textures = new Map(); this.framebuffers = new Map(); this.samplers = new Map();
    this.buffers = new Map(); this.stages = new Map(); this.programs = new Map();
    this.pipelines = new Map(); this.modules = new Map(); this.gpuSamplers = new Map();
    this.unit = 0; this.bound = []; this.boundSampler = [];
    this.draw = 0; this.read = 0; this.current = 0;
    this.blend = false; this.blendFunc = [1, 0]; this.scissorOn = false; this.scissor = [0, 0, 0, 0];
    this.clearColor = [0, 0, 0, 0]; this.alignment = 4; this.rowLength = 0;
    this.serial = 1; this.encoder = null; this.pass = null; this.garbage = [];
    this.uniformData = new Uint8Array(UNIFORMS); this.uniformEnd = 0; this.uniformAt = 0;
    this.uniformBuffer = device.createBuffer({ size: UNIFORMS, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
    const { VERTEX, FRAGMENT } = GPUShaderStage;
    this.uniformLayout = device.createBindGroupLayout({ entries: [
      { binding: 0, visibility: VERTEX | FRAGMENT, buffer: { hasDynamicOffset: true, minBindingSize: 128 } }] });
    this.textureLayout = device.createBindGroupLayout({ entries: [
      { binding: 0, visibility: FRAGMENT, texture: {} }, { binding: 1, visibility: FRAGMENT, sampler: {} }] });
    this.layouts = [0, 1, 2].map(n => device.createPipelineLayout({
      bindGroupLayouts: [this.uniformLayout, this.textureLayout, this.textureLayout].slice(0, n + 1) }));
    this.uniformGroup = device.createBindGroup({ layout: this.uniformLayout, entries: [
      { binding: 0, resource: { buffer: this.uniformBuffer, size: 128 } }] });
    this.helper = device.createShaderModule({ code: helper });
  }

  // memory can move when it grows, so it is looked up every time
  bytes(p, n) { return this.module.HEAPU8.subarray(p, p + n); }
  gen(map, n, p, make) { for (let i = 0; i < n; i++) { map.set(++this.last, make(this.last)); this.module.HEAPU32[(p >> 2) + i] = this.last; } }
  ids(n, p) { return Array.from(this.module.HEAPU32.subarray(p >> 2, (p >> 2) + n)); }

  // ---- objects

  glGenBuffers(n, p) { this.gen(this.buffers, n, p, () => ({ size: 0, gpu: null, used: 0 })); }
  glDeleteBuffers(n, p) { for (const id of this.ids(n, p)) { const b = this.buffers.get(id); if (b?.gpu) this.garbage.push(b.gpu); this.buffers.delete(id); } this.collect(); }
  glBindBuffer(target, id) { if (target === ARRAY_BUFFER) this.vertices = id; else if (target === UNIFORM_BUFFER) this.uniforms = id; }
  glBindBufferBase(target, index, id) { this.glBindBuffer(target, id); }
  glBufferData(target, size, data) {
    if (target === UNIFORM_BUFFER) { if (data) this.glBufferSubData(target, 0, size, data); return; }
    const b = this.buffers.get(this.vertices);
    if (b.gpu) this.garbage.push(b.gpu);
    b.size = size; b.used = 0;
    b.gpu = this.device.createBuffer({ size: (size + 3) & ~3, usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST });
    if (data) this.glBufferSubData(target, 0, size, data);
  }
  glBufferSubData(target, offset, size, data) {
    if (target === UNIFORM_BUFFER) { this.uniformAt = this.pushUniforms(this.bytes(data, size)); return; }
    const b = this.buffers.get(this.vertices);
    if (b.used === this.serial) this.flush();
    this.queue.writeBuffer(b.gpu, offset, this.bytes(data, (size + 3) & ~3));
  }
  pushUniforms(bytes) {
    if (this.uniformEnd + SLOT > UNIFORMS) this.flush();
    const at = this.uniformEnd;
    this.uniformData.set(bytes, at);
    this.uniformEnd += SLOT;
    return at;
  }

  glGenSamplers(n, p) { this.gen(this.samplers, n, p, () => ({ min: 0x2702, mag: LINEAR, wrap: REPEAT })); }
  glDeleteSamplers(n, p) { for (const id of this.ids(n, p)) this.samplers.delete(id); }
  glSamplerParameteri(id, name, value) {
    const s = this.samplers.get(id);
    if (name === 0x2801) s.min = value; else if (name === 0x2800) s.mag = value; else if (name === 0x2802) s.wrap = value;
  }
  glBindSampler(unit, id) { this.boundSampler[unit] = id; }
  gpuSampler(s) {
    const key = `${s.min},${s.mag},${s.wrap === REPEAT}`;
    let g = this.gpuSamplers.get(key);
    if (!g) {
      const mode = s.wrap === REPEAT ? 'repeat' : 'clamp-to-edge';
      this.gpuSamplers.set(key, g = this.device.createSampler({
        addressModeU: mode, addressModeV: mode, magFilter: s.mag === LINEAR ? 'linear' : 'nearest',
        minFilter: s.min & 1 ? 'linear' : 'nearest',
        mipmapFilter: s.min === 0x2703 || s.min === 0x2702 ? 'linear' : 'nearest',
        lodMaxClamp: s.min >= 0x2700 ? 32 : 0 }));
      g.key = key;
    }
    return g;
  }

  glGenTextures(n, p) { this.gen(this.textures, n, p, () => ({ width: 0, height: 0, swizzle: [RED, GREEN, BLUE, ALPHA], gpu: null, used: 0, groups: new Map() })); }
  glDeleteTextures(n, p) {
    for (const id of this.ids(n, p)) { const t = this.textures.get(id); if (t?.gpu) this.garbage.push(t.gpu); this.textures.delete(id); }
    this.collect();
  }
  glActiveTexture(unit) { this.unit = unit - 0x84c0; }
  glBindTexture(target, id) { this.bound[this.unit] = id; }
  texture() { return this.textures.get(this.bound[this.unit]); }
  glTexParameteri(target, name, value) { if (name >= 0x8e42 && name <= 0x8e45) this.texture().swizzle[name - 0x8e42] = value; }
  glPixelStorei(name, value) { if (name === 0xcf5) this.alignment = value; else if (name === 0xcf2) this.rowLength = value; }
  glTexImage2D(target, level, internal, width, height, border, format, type, data) {
    const t = this.texture();
    if (t.gpu) { this.garbage.push(t.gpu); t.gpu = null; }
    Object.assign(t, { width, height, internal, format, type });
    if (data) this.glTexSubImage2D(target, level, 0, 0, width, height, format, type, data);
  }
  // made on first use: only then is it known which channels are swapped
  gpu(t) {
    if (t.gpu) return t.gpu;
    const plain = t.swizzle[0] === RED && t.swizzle[1] === GREEN && t.swizzle[2] === BLUE && t.swizzle[3] === ALPHA;
    const eight = t.type === UBYTE || t.type === U8888 || t.type === U8888_REV;
    t.direct = plain && ((eight && t.type !== U8888 && (t.format === RGBA || t.format === BGRA)) || (t.type === HALF && t.format === RGBA));
    t.gpuFormat = !eight ? 'rgba16float' : (t.format === BGRA && t.direct ? 'bgra8unorm' : 'rgba8unorm') + (srgb.has(t.internal) ? '-srgb' : '');
    return this.make(t, 1);
  }
  make(t, mipLevelCount) {
    t.gpu = this.device.createTexture({ size: [t.width, t.height], format: t.gpuFormat, mipLevelCount,
      usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_DST | GPUTextureUsage.COPY_SRC });
    t.target = t.gpu.createView({ baseMipLevel: 0, mipLevelCount: 1 });
    t.groups = new Map();
    return t.gpu;
  }
  glTexSubImage2D(target, level, x, y, width, height, format, type, data) {
    const t = this.texture(), gpu = this.gpu(t);
    if (!width || !height) return;
    if (t.used === this.serial) this.flush();
    const size = type === FLOAT ? 4 : type === USHORT || type === HALF ? 2 : 1;
    const n = channels[format], bpp = type === U8888 || type === U8888_REV ? 4 : n * size;
    const stride = Math.ceil((this.rowLength || width) * bpp / this.alignment) * this.alignment;
    let pixels = this.bytes(data, stride * (height - 1) + width * bpp), bytesPerRow = stride;
    if (!t.direct) {
      pixels = this.expand(t, pixels, width, height, stride, n, size, format, type);
      bytesPerRow = pixels.byteLength / height;
    }
    this.queue.writeTexture({ texture: gpu, origin: [x, y] }, pixels, { bytesPerRow, rowsPerImage: height }, [width, height]);
  }
  // what WebGPU has no format for: to four channels, with the swizzle applied
  expand(t, src, width, height, stride, n, size, format, type) {
    const float = t.gpuFormat === 'rgba16float';
    const out = float ? new Uint16Array(width * height * 4) : new Uint8Array(width * height * 4);
    const one = float ? 0x3c00 : 255, view = new DataView(src.buffer, src.byteOffset, src.byteLength);
    const order = format === BGR || format === BGRA ? [2, 1, 0, 3] : [0, 1, 2, 3];
    if (type === U8888) order.reverse();
    const from = t.swizzle.map(s => s === 0 ? -1 : s === 1 ? -2 : order[[RED, GREEN, BLUE, ALPHA].indexOf(s)]);
    for (let y = 0, o = 0; y < height; y++)
      for (let x = 0; x < width; x++)
        for (let c = 0; c < 4; c++, o++) {
          const i = from[c];
          if (i < 0) { out[o] = i === -2 ? one : 0; continue; }
          if (i >= n) { out[o] = i === 3 ? one : 0; continue; }
          const at = y * stride + (x * n + i) * size;
          out[o] = size === 1 ? src[at] : type === FLOAT ? halfFloat(view.getFloat32(at, true))
            : type === USHORT ? halfFloat(view.getUint16(at, true) / 65535) : view.getUint16(at, true);
        }
    return out;
  }
  group(t, sampler) {
    let g = t.groups.get(sampler.key);
    if (!g) t.groups.set(sampler.key, g = this.device.createBindGroup({ layout: this.textureLayout, entries: [
      { binding: 0, resource: this.gpu(t).createView() }, { binding: 1, resource: sampler }] }));
    t.used = this.serial;
    return g;
  }
  glGenerateMipmap() {
    const t = this.texture(), old = this.gpu(t), levels = Math.floor(Math.log2(Math.max(t.width, t.height))) + 1;
    if (levels === 1) return;
    this.endPass();
    const encoder = this.commands();
    if (old.mipLevelCount === 1) {
      this.make(t, levels);
      encoder.copyTextureToTexture({ texture: old }, { texture: t.gpu }, [t.width, t.height]);
      this.garbage.push(old);
    }
    const sampler = this.gpuSampler({ min: LINEAR, mag: LINEAR, wrap: 0 });
    for (let level = 1; level < levels; level++) {
      const at = this.pushUniforms(new Uint8Array(new Float32Array([-1, 1, 1, -1, 0, 0, 1, 1]).buffer));
      const pass = this.commands().beginRenderPass({ colorAttachments: [{
        view: t.gpu.createView({ baseMipLevel: level, mipLevelCount: 1 }), loadOp: 'clear', storeOp: 'store' }] });
      pass.setPipeline(this.helperPipeline('blit', t.gpuFormat));
      pass.setBindGroup(0, this.uniformGroup, [at]);
      pass.setBindGroup(1, this.device.createBindGroup({ layout: this.textureLayout, entries: [
        { binding: 0, resource: t.gpu.createView({ baseMipLevel: level - 1, mipLevelCount: 1 }) }, { binding: 1, resource: sampler }] }));
      pass.draw(4); pass.end();
    }
    t.used = this.serial;
  }

  // ---- programs

  glCreateShader() { this.stages.set(++this.last, null); return this.last; }
  glDeleteShader(id) { this.stages.delete(id); }
  glShaderSource(id, n, text) {
    const [preamble, body] = this.ids(n, text).map(p => this.module.UTF8ToString(p));
    const shader = this.shaders[hash(body)];
    if (!shader) throw new Error('A shader of GTK has no translation: shaders.json is from another version of GTK');
    const value = name => +new RegExp(`#define ${name} (\\d+)u`).exec(preamble)[1];
    this.stages.set(id, { shader, web_flags: value('GSK_FLAGS'), web_color_states: value('GSK_COLOR_STATES'), web_variation: value('GSK_VARIATION') });
  }
  glCreateProgram() { this.programs.set(++this.last, null); return this.last; }
  glAttachShader(program, stage) { this.programs.set(program, this.stages.get(stage)); }
  glDeleteProgram(id) { this.programs.delete(id); }
  glUseProgram(id) { this.program = id; }

  shaderModule(shader, stage) {
    const key = shader.name + stage;
    let m = this.modules.get(key);
    if (!m) {
      const code = shader[stage];
      this.modules.set(key, m = { module: this.device.createShaderModule({ code, label: key }),
        constants: Array.from(code.matchAll(/^override (\w+)/gm), r => r[1]) });
    }
    return m;
  }
  blendState() {
    if (!this.blend) return undefined;
    const c = { srcFactor: factors[this.blendFunc[0]], dstFactor: factors[this.blendFunc[1]] };
    return { color: c, alpha: c };
  }
  pipeline(target, border) {
    const blend = this.blend ? this.blendFunc.join() : '-', key = `${this.program}|${target.format}|${blend}|${border}|${target.flip}`;
    let p = this.pipelines.get(key);
    if (p) return p;
    const program = this.programs.get(this.program), { shader } = program;
    const values = { ...program, web_border_bits: border, web_flip: target.flip };
    const stage = name => {
      const { module, constants } = this.shaderModule(shader, name);
      return { module, entryPoint: 'main', constants: Object.fromEntries(constants.map(c => [c, values[c]])) };
    };
    p = this.device.createRenderPipeline({ label: shader.name, layout: this.layouts[shader.textures],
      vertex: { ...stage('vertex'), buffers: [{ arrayStride: shader.stride, stepMode: 'instance', attributes: shader.attributes }] },
      fragment: { ...stage('fragment'), targets: [{ format: target.format, blend: this.blendState() }] } });
    this.pipelines.set(key, p);
    return p;
  }
  helperPipeline(entry, format) {
    const key = entry + format;
    let p = this.pipelines.get(key);
    const c = { srcFactor: 'constant', dstFactor: 'zero' };
    if (!p) this.pipelines.set(key, p = this.device.createRenderPipeline({ label: key, layout: this.layouts[entry === 'blit' ? 1 : 0],
      vertex: { module: this.helper, entryPoint: entry === 'blit' ? 'v' : 'full' },
      fragment: { module: this.helper, entryPoint: entry, targets: [{ format, blend: entry === 'blit' ? undefined : { color: c, alpha: c } }] },
      primitive: { topology: entry === 'blit' ? 'triangle-strip' : 'triangle-list' } }));
    return p;
  }

  // ---- drawing

  glGenFramebuffers(n, p) { this.gen(this.framebuffers, n, p, () => 0); }
  glDeleteFramebuffers(n, p) { for (const id of this.ids(n, p)) this.framebuffers.delete(id); }
  glFramebufferTexture2D(target, attachment, textarget, texture) { this.framebuffers.set(target === READ_FRAMEBUFFER ? this.read : this.draw, texture); }
  glBindFramebuffer(target, id) {
    if (target !== READ_FRAMEBUFFER) { if (id !== this.draw) this.endPass(); this.draw = id; }
    if (target === FRAMEBUFFER || target === READ_FRAMEBUFFER) this.read = id;
  }
  makeCurrent(id) { if (id !== this.current) { if (!this.draw) this.endPass(); this.current = id; } }

  // Row 0 of a texture is at the top for WebGPU and at the bottom for OpenGL,
  // so what GSK draws into a texture is mirrored (flip). Framebuffer 0 is the
  // canvas, which GSK mirrors itself.
  target(fb) {
    if (fb) {
      const t = this.textures.get(this.framebuffers.get(fb));
      this.gpu(t);
      return { view: t.target, texture: t.gpu, width: t.width, height: t.height, format: t.gpuFormat, flip: -1, t };
    }
    const s = this.surface(this.current);
    if (!s) return null;
    if (!s.back || s.back.width !== s.width || s.back.height !== s.height) {
      if (s.back) this.garbage.push(s.back.gpu);
      const gpu = this.device.createTexture({ size: [s.width, s.height], format: this.screenFormat,
        usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_SRC | GPUTextureUsage.TEXTURE_BINDING });
      s.back = { gpu, view: gpu.createView(), width: s.width, height: s.height };
    }
    return { view: s.back.view, texture: s.back.gpu, width: s.width, height: s.height, format: this.screenFormat, flip: 1 };
  }
  commands() { return this.encoder ??= this.device.createCommandEncoder(); }
  endPass() { if (this.pass) { this.pass.end(); this.pass = null; } }
  begin(target, clear) {
    if (this.pass && !clear) return this.pass;
    this.endPass();
    if (target.t) target.t.used = this.serial;
    const [r, g, b, a] = this.clearColor;
    this.pass = this.commands().beginRenderPass({ colorAttachments: [{ view: target.view, storeOp: 'store',
      ...(clear ? { loadOp: 'clear', clearValue: { r, g, b, a } } : { loadOp: 'load' }) }] });
    this.set = {};
    return this.pass;
  }
  // the scissor in rows from the top, kept inside the target; null when empty
  area(target) {
    if (!this.scissorOn) return [0, 0, target.width, target.height];
    let [x, y, w, h] = this.scissor;
    if (target.flip === 1) y = target.height - y - h;
    const x1 = Math.min(x + w, target.width), y1 = Math.min(y + h, target.height);
    x = Math.max(x, 0); y = Math.max(y, 0);
    return x1 > x && y1 > y ? [x, y, x1 - x, y1 - y] : null;
  }

  glEnable(cap) { if (cap === BLEND) this.blend = true; else if (cap === SCISSOR_TEST) this.scissorOn = true; }
  glDisable(cap) { if (cap === BLEND) this.blend = false; else if (cap === SCISSOR_TEST) this.scissorOn = false; }
  glBlendFunc(src, dst) { this.blendFunc = [src, dst]; }
  glScissor(...box) { this.scissor = box; }
  glViewport(x, y, w, h) { this.viewport = [x, y, w, h]; }  // GSK always uses all of the target
  glClearColor(...color) { this.clearColor = color; }
  glClear() {
    const target = this.target(this.draw), area = target && this.area(target);
    if (!area) return;
    if (area[2] === target.width && area[3] === target.height) { this.begin(target, true); return; }
    const pass = this.begin(target);
    pass.setPipeline(this.helperPipeline('white', target.format));
    pass.setBlendConstant(this.clearColor);
    pass.setBindGroup(0, this.uniformGroup, [0]);
    pass.setScissorRect(...area);
    pass.draw(3);
    this.set = {};
  }
  glDrawArraysInstancedBaseInstance(mode, first, count, instances, base) {
    const target = this.target(this.draw), area = target && this.area(target);
    if (!area) return;
    const { shader } = this.programs.get(this.program), textures = [];
    let border = 0;
    for (let i = 0; i < shader.textures; i++) {
      const t = this.textures.get(this.bound[3 * i]), s = this.samplers.get(this.boundSampler[3 * i]);
      if (s.wrap === CLAMP_TO_BORDER) border |= 1 << i;
      textures.push(this.group(t, this.gpuSampler(s)));
    }
    const pass = this.begin(target), set = this.set, pipeline = this.pipeline(target, border);
    if (set.pipeline !== pipeline) pass.setPipeline(set.pipeline = pipeline);
    if (set.at !== this.uniformAt) pass.setBindGroup(0, this.uniformGroup, [set.at = this.uniformAt]);
    for (let i = 0; i < textures.length; i++) if (set[i] !== textures[i]) pass.setBindGroup(i + 1, set[i] = textures[i]);
    const buffer = this.buffers.get(this.vertices);
    if (set.buffer !== buffer.gpu) pass.setVertexBuffer(0, set.buffer = buffer.gpu);
    buffer.used = this.serial;
    const scissor = area.join();
    if (set.scissor !== scissor) { pass.setScissorRect(...area); set.scissor = scissor; }
    pass.draw(count, instances, first, base);
  }
  glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter) {
    const from = this.target(this.read), to = this.target(this.draw);
    if (!from || !to) return;
    this.endPass();
    // in rows from the top
    if (from.flip === 1) { sy0 = from.height - sy0; sy1 = from.height - sy1; }
    if (to.flip === 1) { dy0 = to.height - dy0; dy1 = to.height - dy1; }
    const w = sx1 - sx0, h = sy1 - sy0;
    if (from.format === to.format && w > 0 && h > 0 && dx1 - dx0 === w && dy1 - dy0 === h && sx0 >= 0 && sy0 >= 0 && dx0 >= 0 && dy0 >= 0 &&
        sx1 <= from.width && sy1 <= from.height && dx1 <= to.width && dy1 <= to.height && to.t) {
      this.commands().copyTextureToTexture({ texture: from.texture, origin: [sx0, sy0] }, { texture: to.texture, origin: [dx0, dy0] }, [w, h]);
    } else {
      const X = x => x / to.width * 2 - 1, Y = y => 1 - y / to.height * 2;
      const at = this.pushUniforms(new Uint8Array(new Float32Array([X(dx0), Y(dy0), X(dx1), Y(dy1),
        sx0 / from.width, sy0 / from.height, sx1 / from.width, sy1 / from.height]).buffer));
      const pass = this.begin(to);
      pass.setPipeline(this.helperPipeline('blit', to.format));
      pass.setBindGroup(0, this.uniformGroup, [at]);
      pass.setBindGroup(1, this.device.createBindGroup({ layout: this.textureLayout, entries: [
        { binding: 0, resource: from.texture.createView({ baseMipLevel: 0, mipLevelCount: 1 }) },
        { binding: 1, resource: this.gpuSampler({ min: filter, mag: filter, wrap: 0 }) }] }));
      pass.draw(4);
      this.endPass();
    }
    if (from.t) from.t.used = this.serial;
    if (to.t) to.t.used = this.serial;
  }

  glGetIntegerv(name, p) {
    const values = { 0xc10: this.scissor, 0xba2: this.viewport, 0xd33: [this.device.limits.maxTextureDimension2D] }[name] ?? [0];
    this.module.HEAP32.set(values, p >> 2);
  }
  // Reading back takes a wait, which C cannot do here. The site does not need it.
  glReadPixels(x, y, w, h, format, type, p) {
    if (!this.warned) console.warn('gl.mjs: reading pixels back is not possible');
    this.warned = true;
    this.bytes(p, w * h * (type === FLOAT ? 16 : type === HALF || type === USHORT ? 8 : 4)).fill(0);
  }

  glFlush() { this.flush(); }
  flush() {
    this.endPass();
    if (this.encoder) {
      if (this.uniformEnd) this.queue.writeBuffer(this.uniformBuffer, 0, this.uniformData, 0, this.uniformEnd);
      this.queue.submit([this.encoder.finish()]);
      this.encoder = null;
    }
    // the uniforms that are current stay so for what is drawn next
    if (this.uniformAt) this.uniformData.copyWithin(0, this.uniformAt, this.uniformAt + SLOT);
    this.uniformAt = 0; this.uniformEnd = SLOT;
    this.serial++;
    this.collect();
  }
  // what is deleted can still be in use by commands that are not submitted
  collect() { if (!this.encoder) { for (const g of this.garbage) g.destroy(); this.garbage.length = 0; } }

  // the end of a frame: what is drawn goes to the canvas
  present(id) {
    const s = this.surface(id);
    this.endPass();
    if (s?.back) {
      if (!s.context) {
        s.context = s.canvas.getContext('webgpu');
        s.context.configure({ device: this.device, format: this.screenFormat, alphaMode: 'premultiplied',
          usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_DST });
      }
      s.fit();
      this.commands().copyTextureToTexture({ texture: s.back.gpu }, { texture: s.context.getCurrentTexture() }, [s.back.width, s.back.height]);
    }
    this.flush();
  }
}
