// The keyboard of a phone. It only opens for a field of the page, so there is
// one nobody sees, and what happens in it is done in the GTK entry that has
// the focus. A phone corrects and completes whole words; only the difference
// with what was in the field before counts.

const FILL = '........';       // so that there is something to take away in an empty field
const KINDS = [null, { inputMode: 'text' }, { inputMode: 'email' }, { inputMode: 'text', type: 'password' }];

export class Keyboard {
  constructor(module, gdk, root) {
    Object.assign(this, { module, gdk, root });
    const i = this.input = document.createElement('input');
    // 16px: less makes an iPhone zoom in
    i.style.cssText = 'position:absolute;left:0;top:0;width:1px;height:1px;padding:0;border:0;opacity:0;font-size:16px;pointer-events:none';
    for (const [k, v] of Object.entries({ autocapitalize: 'off', autocorrect: 'off', autocomplete: 'off', spellcheck: 'false', 'aria-hidden': 'true', tabindex: '-1' })) i.setAttribute(k, v);
    root.append(i);
    i.addEventListener('input', () => this.typed());
    i.addEventListener('compositionend', () => this.typed());
    // letters come as "input", also from a real keyboard; the rest are keys as always
    for (const type of ['keydown', 'keyup'])
      i.addEventListener(type, e => { if (!e.ctrlKey && !e.metaKey && !e.altKey && ([...e.key].length === 1 || ['Backspace', 'Unidentified', 'Process', 'Dead'].includes(e.key))) e.stopPropagation(); });
    // Enter goes to the next entry: be there before the next letter
    window.addEventListener('keydown', e => { if (this.open && (e.key === 'Enter' || e.key === 'Tab')) { gdk.run(); this.look(); } });
    // before the page may no longer open a keyboard, and once more when a dialog has come
    root.addEventListener('pointerup', e => {
      if (e.pointerType !== 'touch') return;
      gdk.run();
      this.look(true);
      this.until = performance.now() + 800;
      this.follow();
    });
    window.visualViewport?.addEventListener('resize', () => this.fit());
    window.visualViewport?.addEventListener('scroll', () => this.fit());
    this.fit();
  }

  get open() { return document.activeElement === this.input; }

  // The focus moves on by itself too: to the next entry, or away with a dialog.
  follow() {
    clearTimeout(this.timer);
    this.look();
    if (this.open || performance.now() < this.until) this.timer = setTimeout(() => this.follow(), 100);
  }

  look(tapped) {
    const { input: i, module: m } = this, kind = KINDS[m._site_typing()], where = m._site_typing_in();
    if (!kind) {
      this.where = 0;
      if (this.open) this.root.focus({ preventScroll: true });
      return;
    }
    if (this.where !== where) {
      i.type = kind.type ?? 'text';
      i.inputMode = kind.inputMode;
    }
    // the cursor may be elsewhere now
    if (this.where !== where || tapped) this.fill();
    this.where = where;
    if (!this.open) i.focus({ preventScroll: true });
  }

  fill() {
    this.input.value = this.was = FILL;
    this.input.setSelectionRange(FILL.length, FILL.length);
  }

  typed() {
    const was = [...this.was], now = [...this.input.value];
    this.was = this.input.value;
    let same = 0;
    while (same < was.length && was[same] === now[same]) same++;
    const time = performance.now(), press = key => { for (const p of [1, 0]) this.gdk.send(p, key, false, 0, time); };
    for (let n = same; n < was.length; n++) press('Backspace');
    for (const key of now.slice(same)) press(key);
    this.gdk.wake();
    if (now.length < 4) this.fill();
  }

  // An iPhone puts its keyboard over the page, which then has to be less high.
  fit() {
    const v = window.visualViewport;
    if (!v || v.scale > 1.01) return;
    const less = innerHeight - v.height > 60;
    this.root.style.height = less ? v.height + 'px' : '';
    this.root.style.top = less ? v.offsetTop + 'px' : '';
    this.root.style.bottom = less ? 'auto' : '';
    clearTimeout(this.shown);
    if (this.open) this.shown = setTimeout(() => { this.module._site_typing_show(); this.gdk.wake(); }, 150);
  }
}
