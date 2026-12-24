// Opens _site/ in headless Chromium, with WebGPU and with Cairo, and checks
// that the app starts without warnings, draws, and answers a click and "back".
//   npm install playwright && npx playwright install chromium && node test/smoke.mjs [folder for pictures] [webgpu|cairo|phone]
import { chromium, devices } from 'playwright';
import { createServer } from 'http';
import { readFile, writeFile } from 'fs/promises';

const site = new URL('../_site', import.meta.url).pathname, [pictures, only] = process.argv.slice(2);
const types = { html: 'text/html', mjs: 'text/javascript', wasm: 'application/wasm', json: 'application/json', webp: 'image/webp', png: 'image/png' };
// what SplashCloud answers, for two apps
const app = (id, name, more = '') => `<component type="desktop-application"><id>${id}</id><name>${name}</name><summary>To try it</summary><categories><category>Game</category></categories><bundle type="flatpak">app/${id}/x86_64/stable</bundle>${more}</component>`;
const store = {
  'index.xml': `<components>${app('org.example.One', 'One')}${app('org.example.Two', 'Two')}</components>`,
  'app/org.example.One.xml': app('org.example.One', 'One', '<description><p>All about it.</p></description>'),
  'front.json': JSON.stringify({ version: 1, today: 'org.example.One', popular: ['org.example.Two', 'org.example.One'] }),
  'about/org.example.One': JSON.stringify({ download: 1e6, disk: 2e6, metadata: '[Context]\nshared=network;\n' }),
  'reviews/org.example.One': '[]',
};
const asked = new Set();
let sent = '';     // the new account
const server = createServer(async (q, r) => {
  if (q.url.startsWith('/api/v1/')) {
    let body = '';
    for await (const part of q) body += part;
    const json = (code, what) => { r.writeHead(code, { 'content-type': 'application/json' }); r.end(JSON.stringify(what)); };
    if (q.url === '/api/v1/account' && q.method === 'POST') { sent = body; const { email, name } = JSON.parse(body); json(201, { email, name, token: 'a'.repeat(64) }); }
    else if (q.url === '/api/v1/devices') json(200, [{ id: 1, name: 'This', kind: 'browser', seen: 0, this: true }]);
    else if (q.url.startsWith('/api/v1/items')) json(200, { clock: 0, items: [] });
    else json(404, {});
    return;
  }
  if (q.url.startsWith('/store/')) {
    const what = q.url.slice(7);
    asked.add(what);
    // an icon that is not there is an error in the console, so any picture will do
    if (what.startsWith('icon/')) { r.writeHead(200, { 'content-type': 'image/png' }); r.end(await readFile(site + '/favicon.png')); return; }
    r.writeHead(store[what] ? 200 : 404); r.end(store[what]); return;
  }
  const path = new URL(q.url, 'http://x').pathname.replace(/\/$/, '/index.html');
  try { const f = await readFile(site + path); r.writeHead(200, { 'content-type': types[path.split('.').pop()] ?? 'application/octet-stream' }); r.end(f); }
  catch { r.writeHead(404); r.end(); }
});
await new Promise(r => server.listen(0, r));
const browser = await chromium.launch({ args: ['--enable-unsafe-webgpu', '--use-webgpu-adapter=swiftshader', '--ignore-gpu-blocklist'] });

// Without a graphics card headless Chromium cannot make the texture behind a
// WebGPU canvas, so the canvas gets an ordinary texture that can be read back.
function readable() {
  const get = HTMLCanvasElement.prototype.getContext;
  HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
    if (type !== 'webgpu') return get.call(this, type, ...rest);
    const canvas = this; let config, texture;
    return canvas.fake = {
      configure(c) { config = c; },
      getCurrentTexture() {
        if (texture?.width !== canvas.width || texture?.height !== canvas.height)
          texture = config.device.createTexture({ size: [canvas.width, canvas.height], format: config.format, usage: config.usage | GPUTextureUsage.COPY_SRC });
        return texture;
      },
    };
  };
}
async function read() {
  const { gl, gdk } = globalThis.site, canvas = [...gdk.surfaces.values()].find(s => s.canvas.fake).canvas;
  const texture = canvas.fake.getCurrentTexture(), { width, height } = texture, row = Math.ceil(width / 64) * 256;
  const buffer = gl.device.createBuffer({ size: row * height, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ });
  const encoder = gl.device.createCommandEncoder();
  encoder.copyTextureToBuffer({ texture }, { buffer, bytesPerRow: row }, [width, height]);
  gl.queue.submit([encoder.finish()]);
  await buffer.mapAsync(GPUMapMode.READ);
  const from = new Uint8Array(buffer.getMappedRange()), image = new ImageData(width, height), swap = texture.format.startsWith('bgra');
  for (let y = 0, o = 0; y < height; y++)
    for (let x = 0, i = y * row; x < width; x++, i += 4, o += 4) {
      image.data[o] = from[i + (swap ? 2 : 0)]; image.data[o + 1] = from[i + 1]; image.data[o + 2] = from[i + (swap ? 0 : 2)]; image.data[o + 3] = from[i + 3];
    }
  const out = new OffscreenCanvas(width, height);
  out.getContext('2d').putImageData(image, 0, 0);
  return out;
}

let failed = false;
const check = (ok, what) => { console.log(ok ? 'ok  ' : 'FAIL', what); failed ||= !ok; };
for (const mode of ['webgpu', 'cairo']) {
  if (only && only !== mode) continue;
  const page = await browser.newPage({ viewport: { width: 1280, height: 900 }, permissions: ['clipboard-read', 'clipboard-write'] }), problems = [];
  page.on('console', m => { if (['error', 'warning'].includes(m.type()) && m.text().trim()) problems.push(m.text()); });
  page.on('pageerror', e => problems.push(e.stack));
  if (mode === 'webgpu') await page.addInitScript(readable);
  await page.goto(`http://localhost:${server.address().port}/${mode === 'cairo' ? '?cairo' : ''}`);
  await page.waitForFunction(() => document.documentElement.dataset.ready, null, { timeout: 60000 }).catch(() => {});
  check(await page.evaluate(() => document.documentElement.dataset.ready) === mode, `${mode}: started`);
  await page.waitForTimeout(1500);
  const [colors, png] = await page.evaluate(`(async () => {
    const canvas = ${mode === 'webgpu' ? `await (${read})()` : `[...site.gdk.surfaces.values()][0].canvas`};
    const data = canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data, colors = new Set();
    for (let i = 0; i < data.length; i += 4) colors.add(data[i] << 16 | data[i + 1] << 8 | data[i + 2]);
    const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    copy.getContext('2d').drawImage(canvas, 0, 0);
    return [colors.size, copy.toDataURL()];
  })()`);
  if (pictures) await writeFile(`${pictures}/${mode}.png`, Buffer.from(png.split(',')[1], 'base64'));
  check(colors > 500, `${mode}: drew something (${colors} colors)`);
  await page.mouse.click(645, 23);
  await page.waitForTimeout(500);
  check(page.url().endsWith('#apps'), `${mode}: a click opens Apps`);
  await page.goBack();
  await page.waitForTimeout(500);
  check(!page.url().includes('#'), `${mode}: back`);

  // the Store: straight to an app, and from there to a category and back
  const at = `http://localhost:${server.address().port}`;
  await page.goto('about:blank');
  asked.clear();
  await page.goto(`${at}/?service=${at}${mode === 'cairo' ? '&cairo' : ''}#apps/org.example.One`);
  const titled = t => page.waitForFunction(t => document.title.startsWith(t), t, { timeout: 15000 }).then(() => true, () => false);
  check(await titled('One –'), `${mode}: the address opens an app`);
  await page.waitForTimeout(500);
  check(['index.xml', 'app/org.example.One.xml', 'about/org.example.One', 'reviews/org.example.One'].every(x => asked.has(x)), `${mode}: asked for the app`);
  // a tooltip that has been there is no trouble for the next layout
  await page.mouse.move(1256, 24, { steps: 4 });
  await page.waitForTimeout(1200);
  await page.mouse.move(700, 600, { steps: 4 });
  await page.waitForTimeout(300);
  await page.setViewportSize({ width: 1270, height: 890 });
  await page.waitForTimeout(300);
  await page.mouse.click(70, 309);
  check(await titled('Play –') && page.url().endsWith('#apps/in/play'), `${mode}: a category`);
  await page.goBack();
  check(await titled('One –'), `${mode}: back to the app`);

  // a new account: the server gets no password, and the tab keeps who it is
  sent = '';
  await page.setViewportSize({ width: 1280, height: 900 });
  await page.evaluate(() => { location.hash = '#account'; });
  check(await titled('Account –'), `${mode}: the account`);
  await page.waitForTimeout(500);
  await page.mouse.click(835, 172);
  await page.waitForTimeout(700);
  await page.evaluate(() => navigator.clipboard.writeText('ann@example.org'));
  await page.keyboard.press('Control+V');
  await page.waitForTimeout(200);
  await page.keyboard.press('Control+A');
  await page.evaluate(() => navigator.clipboard.writeText('other'));
  await page.keyboard.press('Control+C');
  await page.waitForTimeout(200);
  check(await page.evaluate(() => navigator.clipboard.readText()) === 'ann@example.org', `${mode}: copy and paste`);
  await page.keyboard.press('End');
  for (const text of ['', 'Ann', 'a long password', 'a long password']) {
    await page.keyboard.type(text);
    await page.keyboard.press('Enter');
  }
  const kept = await page.waitForFunction(() => sessionStorage.account, null, { timeout: 20000 }).then(h => h.jsonValue(), () => '{}');
  check(JSON.parse(kept).email === 'ann@example.org' && sent.includes('"recovery_key"'), `${mode}: made an account`);
  check(sent && !sent.includes('a long password') && !sent.includes(JSON.parse(kept).key), `${mode}: without telling the password or the key`);
  await page.waitForTimeout(500);
  check(!problems.length, `${mode}: no warnings ${problems.join('\n')}`);
  await page.close();
}

// A phone: Get asks who it is, its keyboard types, and it stays signed in.
if (!only || only === 'phone') {
  const phone = await browser.newContext({ ...devices['Pixel 7'] }), problems = [], at = `http://localhost:${server.address().port}`;
  const open = async () => {
    const page = await phone.newPage();
    page.on('console', m => { if (['error', 'warning'].includes(m.type()) && m.text().trim()) problems.push(m.text()); });
    page.on('pageerror', e => problems.push(e.stack));
    await page.goto(`${at}/?cairo&service=${at}#apps/org.example.One`);
    await page.waitForFunction(() => document.title.startsWith('One –'), null, { timeout: 60000 }).catch(() => {});
    await page.waitForTimeout(1000);
    return page;
  };
  let page = await open();
  const cdp = await phone.newCDPSession(page), field = () => page.evaluate(() => document.activeElement.tagName === 'INPUT' && document.activeElement.type);
  const tap = async (x, y) => { await page.touchscreen.tap(x, y); await page.waitForTimeout(1200); };
  const picture = async name => { if (pictures) await page.screenshot({ path: `${pictures}/phone-${name}.png` }); };
  // the way a keyboard on a screen does it: a word that grows, and is corrected
  const type = async (...words) => {
    for (const text of words) await cdp.send('Input.imeSetComposition', { text, selectionStart: text.length, selectionEnd: text.length });
    await cdp.send('Input.insertText', { text: words.at(-1) });
    await page.waitForTimeout(300);
  };
  sent = '';
  await tap(175, 194);
  await picture('get');
  check(await field() === false, 'phone: no keyboard without an entry');
  await tap(206, 479);
  await picture('account');
  check(await field() === 'text', 'phone: a keyboard for the address');
  await type('a', 'amn@exam', 'ann@example.orgg');
  await page.keyboard.press('Backspace');
  await page.keyboard.press('Enter');
  await type('An', 'Ann');
  await page.keyboard.press('Enter');
  await page.waitForTimeout(400);
  check(await field() === 'password', 'phone: a keyboard for the password');
  for (let i = 0; i < 2; i++) {
    await type('a long password');
    await page.keyboard.press('Enter');
    await page.waitForTimeout(300);
  }
  const kept = await page.waitForFunction(() => localStorage.account, null, { timeout: 20000 }).then(h => h.jsonValue(), () => '{}');
  check(JSON.parse(kept).email === 'ann@example.org' && JSON.parse(sent || '{}').name === 'Ann', 'phone: made an account from Get');
  await page.waitForTimeout(800);
  await picture('code');
  await page.close();
  page = await open();
  await tap(175, 194);
  await picture('again');
  check(await page.evaluate(() => !!localStorage.account), 'phone: still signed in after coming back');
  check(!problems.length, `phone: no warnings ${problems.join('\n')}`);
  await phone.close();
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
