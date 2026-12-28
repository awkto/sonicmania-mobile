// SPDX-License-Identifier: MIT
// sonicmania-mobile: on-screen gamepad for the web build.
// Same layout file and hit-testing rules as the Android TouchControlsView (controls/layout.json).
// Writes a button bitmask into the engine via Module._web_set_touchpad (TouchPadInputDevice).
'use strict';

const PAD = { UP: 1, DOWN: 2, LEFT: 4, RIGHT: 8, A: 16, B: 32, X: 64, Y: 128, START: 256, SELECT: 512 };
const GEAR = 1 << 30; // UI-only, opens settings, never sent to the engine
const FF = 1 << 29;   // UI-only, fast-forward while held
const MAPB = 1 << 28; // UI-only, opens the level map
const ZOOMB = 1 << 27; // UI-only, cycles the zoom level
const POCKET = 1 << 26; // UI-only, the shield in the pocket (shown while there is one)
const UI_BITS = GEAR | FF | MAPB | ZOOMB | POCKET;
const SHIELDS = [null, [90, 140, 230], [110, 210, 230], [240, 120, 50], [240, 215, 80]]; // blue, bubble, fire, lightning

class TouchControls {
  constructor(canvas, layout, overlay, onMask, onSettings) {
    this.onSettings = onSettings;
    this.ffOn = false;
    this.ffSpeed = 3;
    this.onSpeed = null;
    this.haptics = true;
    this.c = canvas;
    this.ctx = canvas.getContext('2d');
    this.cfg = layout[overlay ? 'landscape' : 'portrait'] || {};
    this.overlay = overlay;
    this.onMask = onMask;
    this.pointers = new Map(); // pointerId -> {ctrl, mask}
    this.mask = 0;
    for (const ev of ['pointerdown', 'pointermove', 'pointerup', 'pointercancel', 'lostpointercapture'])
      canvas.addEventListener(ev, (e) => this.onPointer(e), { passive: false });
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());
    new ResizeObserver(() => this.resize()).observe(canvas);
    this.resize();
  }

  f(obj, key, def) {
    const o = this.cfg[obj];
    return o && typeof o[key] === 'number' ? o[key] : def;
  }

  resize() {
    const dpr = window.devicePixelRatio || 1;
    const r = this.c.getBoundingClientRect();
    this.c.width = Math.max(1, Math.round(r.width * dpr));
    this.c.height = Math.max(1, Math.round(r.height * dpr));
    this.scale = dpr;
    const w = this.c.width, h = this.c.height, u = Math.min(w, h);
    this.dpadX = this.f('dpad', 'x', 0.25) * w;
    this.dpadY = this.f('dpad', 'y', 0.6) * h;
    this.dpadR = this.f('dpad', 'r', 0.2) * u;
    this.dpadDead = this.f('dpad', 'deadzone', 0.22) * this.dpadR;
    this.abxyX = this.f('abxy', 'x', 0.75) * w;
    this.abxyY = this.f('abxy', 'y', 0.6) * h;
    this.spread = this.f('abxy', 'spread', 0.115) * u;
    this.btnR = this.f('abxy', 'r', 0.075) * u;
    const rect = (name) => {
      const cx = this.f(name, 'x', 0.5) * w, cy = this.f(name, 'y', 0.1) * h;
      const hw = (this.f(name, 'w', 0.15) * u) / 2, hh = (this.f(name, 'h', 0.05) * u) / 2;
      return { l: cx - hw, t: cy - hh, r: cx + hw, b: cy + hh };
    };
    this.selectRect = this.cfg.select ? rect('select') : null; // (not in the layout: no SELECT button)
    this.startRect = rect('start');
    this.gearX = this.f('settings', 'x', 0.07) * w;
    this.gearY = this.f('settings', 'y', 0.08) * h;
    this.gearR = this.f('settings', 'r', 0.045) * u;
    this.mapX = this.f('map', 'x', 0.19) * w;
    this.mapY = this.f('map', 'y', 0.08) * h;
    this.mapR = this.f('map', 'r', 0.045) * u;
    this.zoomX = this.f('zoom', 'x', 0.07) * w;
    this.zoomY = this.f('zoom', 'y', 0.2) * h;
    this.zoomR = this.f('zoom', 'r', 0.045) * u;
    this.pocketX = this.f('pocket', 'x', 0.75) * w;
    this.pocketY = this.f('pocket', 'y', 0.27) * h;
    this.pocketR = this.f('pocket', 'r', 0.06) * u;
    this.ffX = this.f('ff', 'x', 0.93) * w;
    this.ffY = this.f('ff', 'y', 0.08) * h;
    this.ffR = this.f('ff', 'r', 0.045) * u;
    this.opacity = typeof this.cfg.opacity === 'number' ? this.cfg.opacity : this.overlay ? 0.45 : 1;
    this.draw();
  }

  // ---- hit testing (mirrors TouchControlsView.java) ----
  dpadMask(x, y) {
    const dx = x - this.dpadX, dy = y - this.dpadY;
    if (dx * dx + dy * dy < this.dpadDead * this.dpadDead) return 0;
    let ang = (Math.atan2(-dy, dx) * 180) / Math.PI;
    if (ang < 0) ang += 360;
    const sector = Math.floor(((ang + 22.5) % 360) / 45);
    return [PAD.RIGHT, PAD.RIGHT | PAD.UP, PAD.UP, PAD.UP | PAD.LEFT, PAD.LEFT, PAD.LEFT | PAD.DOWN, PAD.DOWN, PAD.DOWN | PAD.RIGHT][sector];
  }

  buttonPos(bit) {
    const s = this.spread;
    if (bit === PAD.A) return [this.abxyX, this.abxyY + s];
    if (bit === PAD.B) return [this.abxyX + s, this.abxyY];
    if (bit === PAD.X) return [this.abxyX - s, this.abxyY];
    return [this.abxyX, this.abxyY - s];
  }

  buttonsMask(x, y) {
    let best = 0, bestD = this.btnR * 1.45;
    for (const bit of [PAD.A, PAD.B, PAD.X, PAD.Y]) {
      const [bx, by] = this.buttonPos(bit);
      const d = Math.hypot(x - bx, y - by);
      if (d < bestD) { bestD = d; best = bit; }
    }
    return best;
  }

  inRect(r, x, y) {
    const pad = (r.b - r.t) * 0.6;
    return x >= r.l - pad && x <= r.r + pad && y >= r.t - pad && y <= r.b + pad;
  }

  capture(x, y) {
    if (Math.hypot(x - this.gearX, y - this.gearY) < this.gearR * 1.6) return { ctrl: 'none', mask: GEAR };
    if (Math.hypot(x - this.ffX, y - this.ffY) < this.ffR * 1.6) return { ctrl: 'none', mask: FF };
    if (Math.hypot(x - this.mapX, y - this.mapY) < this.mapR * 1.6) return { ctrl: 'none', mask: MAPB };
    if (this.onZoom && !this.zoomLocked && Math.hypot(x - this.zoomX, y - this.zoomY) < this.zoomR * 1.6) return { ctrl: 'none', mask: ZOOMB };
    if (this.pocket && Math.hypot(x - this.pocketX, y - this.pocketY) < this.pocketR * 1.4) return { ctrl: 'none', mask: POCKET };
    if (Math.hypot(x - this.dpadX, y - this.dpadY) < this.dpadR * 1.35) return { ctrl: 'dpad', mask: this.dpadMask(x, y) };
    if (this.inRect(this.startRect, x, y)) return { ctrl: 'none', mask: PAD.START };
    if (this.selectRect && this.inRect(this.selectRect, x, y)) return { ctrl: 'none', mask: PAD.SELECT };
    if (Math.hypot(x - this.abxyX, y - this.abxyY) < this.spread + this.btnR * 1.6) return { ctrl: 'buttons', mask: this.buttonsMask(x, y) };
    if (!this.overlay && x < this.c.width / 2) return { ctrl: 'dpad', mask: this.dpadMask(x, y) };
    if (!this.overlay) return { ctrl: 'buttons', mask: PAD.A };
    return { ctrl: 'none', mask: 0 };
  }

  onPointer(e) {
    e.preventDefault();
    const r = this.c.getBoundingClientRect();
    const x = (e.clientX - r.left) * this.scale, y = (e.clientY - r.top) * this.scale;
    if (e.type === 'pointerdown') {
      this.c.setPointerCapture(e.pointerId);
      const hit = this.capture(x, y);
      this.pointers.set(e.pointerId, hit);
      if (hit.mask === POCKET && this.onPocket) this.onPocket(); // on the press: it is needed in the middle of a jump
    } else if (e.type === 'pointermove') {
      const p = this.pointers.get(e.pointerId);
      if (p) {
        if (p.ctrl === 'dpad') p.mask = this.dpadMask(x, y);
        else if (p.ctrl === 'buttons') { const m = this.buttonsMask(x, y); if (m) p.mask = m; }
      }
    } else {
      const p = this.pointers.get(e.pointerId);
      this.pointers.delete(e.pointerId);
      if (p && p.mask === GEAR && e.type === 'pointerup' && this.onSettings) this.onSettings();
      if (p && p.mask === MAPB && e.type === 'pointerup' && this.mapEnabled && this.onMap) this.onMap();
      if (p && p.mask === ZOOMB && e.type === 'pointerup' && this.onZoom) this.onZoom();
    }
    let m = 0;
    for (const p of this.pointers.values()) m |= p.mask;
    if (m !== this.mask) {
      if (this.haptics && (m & ~this.mask) && navigator.vibrate) navigator.vibrate(8);
      this.mask = m;
      this.onMask(m & ~UI_BITS);
      const ff = (m & FF) !== 0;
      if (ff !== this.ffOn) { this.ffOn = ff; this.applySpeed(); }
      this.draw();
    }
  }

  applySpeed() { if (this.onSpeed) this.onSpeed(this.ffOn ? this.ffSpeed : 1); }

  release() {
    this.pointers.clear();
    this.mask = 0;
    this.onMask(0);
    if (this.ffOn) { this.ffOn = false; this.applySpeed(); }
    this.draw();
  }

  // ---- drawing ----
  col(rgb, a) { return `rgba(${rgb[0]},${rgb[1]},${rgb[2]},${a * this.opacity})`; }

  draw() {
    const g = this.ctx, w = this.c.width, h = this.c.height, m = this.mask;
    g.clearRect(0, 0, w, h);
    if (!this.overlay) { g.fillStyle = 'rgb(18,18,24)'; g.fillRect(0, 0, w, h); }
    const base = [70, 72, 90], lit = [140, 150, 230], edge = [200, 200, 220];
    const R = this.dpadR, arm = R * 0.36;

    g.fillStyle = this.col([40, 42, 55], 0.9);
    g.beginPath(); g.arc(this.dpadX, this.dpadY, R * 1.08, 0, Math.PI * 2); g.fill();
    for (const [bit, ax, ay] of [[PAD.UP, 0, -1], [PAD.DOWN, 0, 1], [PAD.LEFT, -1, 0], [PAD.RIGHT, 1, 0]]) {
      g.fillStyle = this.col(m & bit ? lit : base, 1);
      const cx = this.dpadX + ax * R * 0.55, cy = this.dpadY + ay * R * 0.55;
      const hw = ax ? R * 0.47 : arm, hh = ay ? R * 0.47 : arm;
      roundRect(g, cx - hw, cy - hh, hw * 2, hh * 2, arm * 0.35); g.fill();
      g.fillStyle = this.col(edge, 0.8);
      const tx = this.dpadX + ax * R * 0.72, ty = this.dpadY + ay * R * 0.72, s = arm * 0.45;
      g.beginPath();
      g.moveTo(tx + ax * s, ty + ay * s);
      g.lineTo(tx - ax * s * 0.6 + ay * s, ty - ay * s * 0.6 + ax * s);
      g.lineTo(tx - ax * s * 0.6 - ay * s, ty - ay * s * 0.6 - ax * s);
      g.closePath(); g.fill();
    }
    g.fillStyle = this.col(base, 1);
    g.fillRect(this.dpadX - arm, this.dpadY - arm, arm * 2, arm * 2);

    const names = ['A', 'B', 'X', 'Y'], bits = [PAD.A, PAD.B, PAD.X, PAD.Y];
    const tints = [[90, 190, 110], [220, 90, 90], [90, 140, 230], [230, 200, 80]];
    g.font = `bold ${Math.round(this.btnR * 0.9)}px system-ui, sans-serif`;
    g.textAlign = 'center'; g.textBaseline = 'middle';
    g.lineWidth = Math.min(w, h) * 0.006;
    for (let i = 0; i < 4; i++) {
      const [bx, by] = this.buttonPos(bits[i]), on = m & bits[i];
      g.fillStyle = this.col(on ? tints[i] : base, 1);
      g.beginPath(); g.arc(bx, by, this.btnR, 0, Math.PI * 2); g.fill();
      g.strokeStyle = this.col(tints[i], 0.9); g.stroke();
      g.fillStyle = on ? this.col([255, 255, 255], 1) : this.col(tints[i], 1);
      g.fillText(names[i], bx, by);
    }
    // settings gear
    g.fillStyle = this.col(m & GEAR ? lit : base, 1);
    g.beginPath(); g.arc(this.gearX, this.gearY, this.gearR, 0, Math.PI * 2); g.fill();
    g.fillStyle = this.col(edge, 0.9);
    const rOut = this.gearR * 0.68, tooth = this.gearR * 0.16;
    for (let i = 0; i < 8; i++) {
      const a = (Math.PI * 2 * i) / 8;
      g.beginPath(); g.arc(this.gearX + Math.cos(a) * rOut, this.gearY + Math.sin(a) * rOut, tooth, 0, Math.PI * 2); g.fill();
    }
    g.beginPath(); g.arc(this.gearX, this.gearY, rOut * 0.95, 0, Math.PI * 2); g.fill();
    g.fillStyle = this.col(m & GEAR ? lit : base, 1);
    g.beginPath(); g.arc(this.gearX, this.gearY, this.gearR * 0.3, 0, Math.PI * 2); g.fill();

    // level map (dimmed outside levels)
    g.save();
    if (!this.mapEnabled) g.globalAlpha = 0.3;
    g.fillStyle = this.col(m & MAPB ? lit : base, 1);
    g.beginPath(); g.arc(this.mapX, this.mapY, this.mapR, 0, Math.PI * 2); g.fill();
    g.strokeStyle = this.col(edge, 0.95); g.lineWidth = this.mapR * 0.12; g.lineJoin = 'round';
    const q = this.mapR * 0.5;
    g.beginPath();
    g.moveTo(this.mapX - q, this.mapY - q * 0.7); g.lineTo(this.mapX - q * 0.33, this.mapY - q); g.lineTo(this.mapX + q * 0.33, this.mapY - q * 0.7);
    g.lineTo(this.mapX + q, this.mapY - q); g.lineTo(this.mapX + q, this.mapY + q * 0.7); g.lineTo(this.mapX + q * 0.33, this.mapY + q);
    g.lineTo(this.mapX - q * 0.33, this.mapY + q * 0.7); g.lineTo(this.mapX - q, this.mapY + q); g.closePath();
    g.moveTo(this.mapX - q * 0.33, this.mapY - q); g.lineTo(this.mapX - q * 0.33, this.mapY + q * 0.7);
    g.moveTo(this.mapX + q * 0.33, this.mapY - q * 0.7); g.lineTo(this.mapX + q * 0.33, this.mapY + q);
    g.stroke();
    g.restore();

    // zoom: magnifier with a minus; the level (0-2) as dots under it
    if (this.onZoom && !this.zoomLocked) { // (hidden while a boss holds the zoom)
      const zl = this.zoomLevel || 0, zx = this.zoomX, zy = this.zoomY, zr = this.zoomR;
      g.fillStyle = this.col(m & ZOOMB || zl ? lit : base, 1);
      g.beginPath(); g.arc(zx, zy, zr, 0, Math.PI * 2); g.fill();
      const lr = zr * 0.34, lx = zx - zr * 0.1, ly = zy - zr * 0.1;
      g.strokeStyle = this.col(zl ? [255, 255, 255] : edge, 0.95); g.lineWidth = Math.max(2, zr * 0.13); g.lineCap = 'round';
      g.beginPath(); g.arc(lx, ly, lr, 0, Math.PI * 2); g.stroke();
      const d = lr * 0.72;
      g.beginPath(); g.moveTo(lx + d, ly + d); g.lineTo(lx + d + zr * 0.3, ly + d + zr * 0.3); g.stroke();
      g.beginPath(); g.moveTo(lx - lr * 0.5, ly); g.lineTo(lx + lr * 0.5, ly); g.stroke();
      const dr = zr * 0.11, dy = zy + zr + dr * 2.2;
      for (let i = 0; i < 2; i++) {
        g.fillStyle = i < zl ? this.col(lit, 1) : this.col(edge, 0.5);
        g.beginPath(); g.arc(zx + (i - 0.5) * dr * 3, dy, dr, 0, Math.PI * 2); g.fill();
      }
    }

    // the pocket: a ball in the colour of the shield in it
    if (this.pocket) {
      const px = this.pocketX, py = this.pocketY, pr = this.pocketR;
      g.fillStyle = this.col(m & POCKET ? lit : base, 1);
      g.beginPath(); g.arc(px, py, pr, 0, Math.PI * 2); g.fill();
      g.strokeStyle = this.col(SHIELDS[this.pocket], 1); g.lineWidth = pr * 0.1; g.stroke();
      g.fillStyle = this.col(SHIELDS[this.pocket], 1);
      g.beginPath(); g.arc(px, py - pr * 0.18, pr * 0.42, 0, Math.PI * 2); g.fill();
      g.fillStyle = this.col([255, 255, 255], 0.75);
      g.beginPath(); g.arc(px - pr * 0.14, py - pr * 0.33, pr * 0.11, 0, Math.PI * 2); g.fill();
      g.fillStyle = this.col(edge, 1);
      g.font = `bold ${Math.round(pr * 0.3)}px system-ui, sans-serif`;
      g.fillText('POCKET', px, py + pr * 0.55);
    }

    // fast-forward toggle
    const ffLit = this.ffOn || (m & FF);
    g.fillStyle = this.col(ffLit ? lit : base, 1);
    g.beginPath(); g.arc(this.ffX, this.ffY, this.ffR, 0, Math.PI * 2); g.fill();
    g.fillStyle = ffLit ? this.col([255, 255, 255], 1) : this.col(edge, 0.95);
    const fs = this.ffR * 0.42;
    for (let i = 0; i < 2; i++) {
      const ox = this.ffX - fs * 0.9 + i * fs * 0.95;
      g.beginPath(); g.moveTo(ox, this.ffY - fs); g.lineTo(ox + fs, this.ffY); g.lineTo(ox, this.ffY + fs); g.closePath(); g.fill();
    }
    if (this.ffOn) {
      g.fillStyle = this.col(lit, 1);
      g.font = `bold ${Math.round(this.ffR * 0.7)}px system-ui, sans-serif`;
      g.fillText(`${this.ffSpeed}x`, this.ffX, this.ffY + this.ffR * 1.55);
    }

    if (this.selectRect) this.pill(this.selectRect, 'SELECT', m & PAD.SELECT, base, lit, edge);
    this.pill(this.startRect, 'START', m & PAD.START, base, lit, edge);
  }

  pill(r, label, on, base, lit, edge) {
    const g = this.ctx, hgt = r.b - r.t;
    g.fillStyle = this.col(on ? lit : base, 1);
    roundRect(g, r.l, r.t, r.r - r.l, hgt, hgt / 2); g.fill();
    g.fillStyle = this.col(edge, 1);
    g.font = `bold ${Math.round(hgt * 0.5)}px system-ui, sans-serif`;
    g.fillText(label, (r.l + r.r) / 2, (r.t + r.b) / 2);
  }
}

function roundRect(g, x, y, w, h, r) {
  g.beginPath();
  g.moveTo(x + r, y);
  g.arcTo(x + w, y, x + w, y + h, r);
  g.arcTo(x + w, y + h, x, y + h, r);
  g.arcTo(x, y + h, x, y, r);
  g.arcTo(x, y, x + w, y, r);
  g.closePath();
}

window.TouchControls = TouchControls;
