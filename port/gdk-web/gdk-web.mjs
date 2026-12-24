// The page's side of the GDK backend: a <canvas> per surface, input, frames
// and the main loop. The C side is in the files next to this one.

const SHIFT = 1, LOCK = 2, CONTROL = 4, ALT = 8, SUPER = 1 << 26;
const mac = /Mac|iPhone|iPad/.test(navigator.platform);

export class Gdk {
  constructor(module, root) {
    this.module = module; this.root = root;
    this.surfaces = new Map();
    this.held = new Map();          // pressed keys: what to say when they are released
    this.wheel = { x: 0, y: 0, state: 0, timer: 0 };
    this.channel = new MessageChannel();
    this.channel.port1.onmessage = () => { this.posted = false; this.run(); };
  }

  // ---- called from C, see library.js

  surfaceNew(id) {
    const canvas = document.createElement('canvas');
    canvas.style.cssText = 'position:absolute;left:0;top:0;display:none;touch-action:none;outline:none';
    canvas.setAttribute('aria-hidden', 'true');
    this.root.append(canvas);
    const s = { canvas, x: 0, y: 0, w: 1, h: 1, width: 1, height: 1,
      // a canvas is emptied by a new size, so that waits until there is a picture for it
      fit() {
        if (canvas.width !== s.width) canvas.width = s.width;
        if (canvas.height !== s.height) canvas.height = s.height;
        canvas.style.width = s.width / s.scale + 'px';
        canvas.style.height = s.height / s.scale + 'px';
      } };
    this.surfaces.set(id, s);
  }
  surfaceDestroy(id) {
    const s = this.surfaces.get(id);
    s.back?.gpu.destroy();
    s.canvas.remove();
    this.surfaces.delete(id);
  }
  surfacePlace(id, x, y, w, h, scale) {
    const s = this.surfaces.get(id);
    Object.assign(s, { x, y, w, h, scale, width: Math.ceil(w * scale), height: Math.ceil(h * scale) });
    s.canvas.style.transform = `translate(${x}px, ${y}px)`;
  }
  surfaceShow(id, visible, z) {
    const { style } = this.surfaces.get(id).canvas;
    style.display = visible ? 'block' : 'none';
    style.zIndex = z;
  }
  putImage(id, data, width, height, stride) {
    const s = this.surfaces.get(id), from = this.module.HEAPU8.subarray(data, data + stride * height);
    const image = new ImageData(width, height), to = image.data;
    for (let y = 0, o = 0; y < height; y++)
      for (let i = y * stride, end = i + width * 4; i < end; i += 4, o += 4) {
        const a = from[i + 3];    // premultiplied BGRA to straight RGBA
        if (!a) continue;
        const f = 255 / a;
        to[o] = from[i + 2] * f; to[o + 1] = from[i + 1] * f; to[o + 2] = from[i] * f; to[o + 3] = a;
      }
    s.fit();
    (s.context ??= s.canvas.getContext('2d')).putImageData(image, 0, 0);
  }
  copy(text) { navigator.clipboard?.writeText(text).catch(() => {}); }   // not without a click or key
  cursor(name) { this.root.style.cursor = name; }
  setting(name) { return name === 'reduced-motion' && matchMedia('(prefers-reduced-motion: reduce)').matches ? 1 : 0; }
  requestFrame() {
    if (this.frame) return;
    this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      this.module._gdk_web_frame();
      this.run();
    });
  }

  // ---- the main loop: GLib's, a few milliseconds at a time

  run() {
    if (this.stopped) return;
    let wait;
    try { wait = this.module._gdk_web_iterate(8); }
    catch (e) { this.stopped = true; this.onerror?.(e); throw e; }
    clearTimeout(this.timer);
    if (wait === 0) this.wake();
    else if (wait > 0) this.timer = setTimeout(() => this.run(), wait);
  }
  wake() { if (!this.posted) { this.posted = true; this.channel.port2.postMessage(0); } }

  // ---- input

  start() {
    const { module: m, root } = this;
    const resize = () => { m._gdk_web_resize(root.clientWidth, root.clientHeight, devicePixelRatio); this.run(); };
    new ResizeObserver(resize).observe(root);
    const dpr = () => { matchMedia(`(resolution: ${devicePixelRatio}dppx)`).addEventListener('change', () => { resize(); dpr(); }, { once: true }); };
    dpr();
    resize();

    const time = e => e.timeStamp >>> 0;
    const at = e => { const r = root.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
    const touch = (type, e) => { m._gdk_web_touch(type, e.pointerId + 1, ...at(e), this.state(e), time(e)); this.wake(); };
    const pointer = (type, e, button = 0) => {
      // GDK wants the buttons as they were before the event
      const buttons = type === 1 ? e.buttons & ~[1, 4, 2][button - 1] : type === 2 ? e.buttons | [1, 4, 2][button - 1] : e.buttons;
      m._gdk_web_pointer(type, ...at(e), button, this.state(e, buttons), time(e));
      this.wake();
    };
    root.addEventListener('pointerdown', e => {
      // a finger does not close the keyboard of a phone; that is for who opened it
      if (e.pointerType !== 'touch' || !root.contains(document.activeElement)) root.focus({ preventScroll: true });
      root.setPointerCapture(e.pointerId);
      e.preventDefault();
      if (e.pointerType === 'touch') touch(0, e); else pointer(1, e, e.button + 1);
    });
    root.addEventListener('pointermove', e => {
      if (e.pointerType === 'touch') touch(1, e);
      // a second button that is pressed or released comes as a move
      else if (e.button >= 0) pointer(e.buttons & [1, 4, 2][e.button] ? 1 : 2, e, e.button + 1);
      else pointer(0, e);
    });
    root.addEventListener('pointerup', e => { if (e.pointerType === 'touch') touch(2, e); else pointer(2, e, e.button + 1); });
    root.addEventListener('pointercancel', e => { if (e.pointerType === 'touch') touch(3, e); });
    root.addEventListener('pointerleave', e => { if (e.pointerType !== 'touch') pointer(3, e); });
    root.addEventListener('contextmenu', e => e.preventDefault());
    root.addEventListener('wheel', e => this.scroll(e), { passive: false });
    root.addEventListener('keydown', e => this.key(1, e));
    root.addEventListener('keyup', e => this.key(0, e));
    // Ctrl+V is left to the browser, which gives the text only then
    document.addEventListener('paste', e => {
      e.preventDefault();
      const p = m.stringToNewUTF8(e.clipboardData.getData('text/plain'));
      m._gdk_web_paste(p);
      m._free(p);
      for (const press of [1, 0]) this.send(press, 'v', false, CONTROL, performance.now());
      this.wake();
    });
    root.addEventListener('blur', () => {   // releases are not seen elsewhere
      for (const [code, key] of this.held) { this.send(0, key, false, 0, performance.now()); this.held.delete(code); }
    });
    root.focus({ preventScroll: true });
  }
  state(e, buttons = 0) {
    return (e.shiftKey ? SHIFT : 0) | (e.getModifierState?.('CapsLock') ? LOCK : 0) | (e.ctrlKey || (mac && e.metaKey) ? CONTROL : 0) |
      (e.altKey ? ALT : 0) | (!mac && e.metaKey ? SUPER : 0) |
      (buttons & 1 ? 1 << 8 : 0) | (buttons & 4 ? 1 << 9 : 0) | (buttons & 2 ? 1 << 10 : 0);
  }

  // The notches of a mouse wheel are spread over some frames, a touchpad already scrolls smoothly.
  scroll(e) {
    if (e.ctrlKey) return;      // zooms the page
    e.preventDefault();
    const w = this.wheel, unit = e.deltaMode === 1 ? 32 : e.deltaMode === 2 ? innerHeight : 1;
    w.x += e.deltaX * unit; w.y += e.deltaY * unit;
    w.state = this.state(e);
    w.smooth = !this.setting('reduced-motion') && (e.deltaMode !== 0 || Math.abs(e.deltaY) >= 50);
    if (!w.running) { w.running = true; this.scrollStep(); }
  }
  scrollStep() {
    const w = this.wheel, m = this.module, now = performance.now();
    const part = d => w.smooth && Math.abs(d) > 2 ? d * 0.28 : d;
    const x = part(w.x), y = part(w.y);
    if (x || y) {
      w.x -= x; w.y -= y; w.last = now;
      m._gdk_web_scroll(x, y, 0, w.state, now);
    } else if (now - w.last > 160) {        // so late that GTK does not let it glide on
      w.running = false;
      m._gdk_web_scroll(0, 0, 1, w.state, now);
      this.wake();
      return;
    }
    this.run();
    requestAnimationFrame(() => this.scrollStep());
  }

  key(press, e) {
    if (e.isComposing || e.key === 'Dead' || e.key === 'Process') return;
    // these stay with the browser: F5, Ctrl+T, Ctrl++, Alt+Left, ...
    const command = e.ctrlKey || e.metaKey;
    if (/^F\d+$/.test(e.key) && e.key !== 'F10') return;
    if (command && !/^([acvxzyACVXZY]|Arrow\w+|Home|End|Backspace|Delete|Enter|Control|Meta)$/.test(e.key)) return;
    if (e.altKey && /^Arrow/.test(e.key)) return;
    if (command && /^v$/i.test(e.key) || e.shiftKey && e.key === 'Insert') return;     // see paste
    let key = press ? e.key : this.held.get(e.code) ?? e.key;
    if (press && command && !e.shiftKey && key.length === 1) key = key.toLowerCase();  // Caps Lock is not for shortcuts
    if (press) this.held.set(e.code, key); else this.held.delete(e.code);
    if (this.send(press, key, e.location === 3, this.state(e), time32(e.timeStamp))) e.preventDefault();
    this.wake();
  }
  send(press, key, keypad, state, time) {
    const m = this.module, p = m.stringToNewUTF8(key);
    const known = m._gdk_web_key(press, p, keypad ? 1 : 0, state, time);
    m._free(p);
    return known;
  }
}
const time32 = t => t >>> 0;
