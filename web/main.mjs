// Starts the app (app/main.c, compiled to site.wasm) and does for it what only
// a page can do: links, the address, and decoding pictures.
import createSite from './site.mjs';
import { Gdk } from './gdk-web.mjs';
import { GL } from './gl.mjs';
import { Keyboard } from './keyboard.mjs';
import settings from './settings.mjs';

const root = document.getElementById('app');
const query = new URLSearchParams(location.search);

async function webgpu() {
  if (query.has('cairo') || sessionStorage.cairo) return null;     // ?cairo: as in a browser without WebGPU
  try {
    const adapter = await navigator.gpu?.requestAdapter();
    return await adapter?.requestDevice() ?? null;
  } catch { return null; }
}

const [module, device, shaders] = await Promise.all([
  createSite(), webgpu(), fetch('shaders.json').then(r => r.json())]);

const page = () => location.hash.slice(1) || 'home';
const gdk = module.gdk = new Gdk(module, root);
globalThis.site = module;     // to look around in the console

// The server with the apps (SplashCloud). Another one only for who works on the site.
const local = ['localhost', '127.0.0.1'].includes(location.hostname);
const service = (local && query.get('service')) || settings.service;

let started = false, stays = 'account' in localStorage && !('account' in sessionStorage);

module.site = {
  open(uri) { window.open(uri, '_blank', 'noopener'); },
  page(name, title) {
    if (!started) return;       // the app begins at its first page, the address may say another
    document.title = name === 'home' ? 'SplashOS' : `${title} – SplashOS`;
    if (name !== page()) history.pushState(null, '', name === 'home' ? location.pathname + location.search : '#' + name);
  },
  async image(id, file) {
    const bitmap = await createImageBitmap(await (await fetch('images/' + file)).blob());
    const { width, height } = bitmap;
    const context = new OffscreenCanvas(width, height).getContext('2d', { willReadFrequently: true });
    context.drawImage(bitmap, 0, 0);
    const pixels = context.getImageData(0, 0, width, height).data, p = module._malloc(pixels.length);
    module.HEAPU8.set(pixels, p);
    module._site_image(id, p, width, height);
    gdk.wake();
  },
  phone: /Android|iPhone|iPad/.test(navigator.userAgent) || navigator.maxTouchPoints > 1 && /Macintosh/.test(navigator.userAgent),   // an iPad says it is a Mac
  stay(on) { stays = on; },
  keep(text) {
    delete sessionStorage.account; delete localStorage.account;
    if (text) (stays ? localStorage : sessionStorage).account = text;
  },
  kept() { return sessionStorage.account ?? localStorage.account ?? ''; },
  // "Firefox on Windows", for the list of devices
  browser() {
    const is = all => all.find(([mark]) => navigator.userAgent.includes(mark))?.[1];
    const name = is([['Edg/', 'Edge'], ['OPR/', 'Opera'], ['Firefox/', 'Firefox'], ['Chrome/', 'Chrome'], ['Safari/', 'Safari']]) ?? 'Browser';
    const on = is([['Android', 'Android'], ['iPhone', 'iPhone'], ['iPad', 'iPad'], ['Windows', 'Windows'], ['Mac OS', 'macOS'], ['Linux', 'Linux']]);
    return on ? `${name} on ${on}` : name;
  },
  ready() { document.documentElement.dataset.ready = device ? 'webgpu' : 'cairo'; },
};

// When something goes wrong the plain text comes back.
const fail = e => { gdk.stopped = true; document.documentElement.classList.remove('app'); document.documentElement.dataset.ready = 'failed'; console.error(e.stack ?? e); };
gdk.onerror = fail;
if (device) {
  module.gl = new GL(device, shaders, module, id => gdk.surfaces.get(id));
  device.addEventListener('uncapturederror', e => console.error(e.error.message));
  // Some browsers have WebGPU but cannot show it on this computer: again, without.
  device.lost.then(({ message }) => { console.warn('WebGPU stopped:', message); sessionStorage.cairo = 1; location.reload(); });
}

document.documentElement.classList.add('app');
try {
  const code = module.callMain([device ? 'webgpu' : 'cairo', service]);
  if (code) throw new Error('The app stopped with ' + code);
  const dark = matchMedia('(prefers-color-scheme: dark)');
  dark.addEventListener('change', () => { module._site_dark(dark.matches); gdk.wake(); });
  module._site_dark(dark.matches);
  const show = () => {
    const name = module.stringToNewUTF8(page());
    module._site_show(name);
    module._free(name);
    gdk.wake();
  };
  addEventListener('popstate', show);
  started = true;
  show();
  gdk.start();
  new Keyboard(module, gdk, root);
} catch (e) { fail(e); }
