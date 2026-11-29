// SPDX-License-Identifier: MIT
// In-game level map for the web build (desktop: M). Pauses the running game, then draws the current
// act's foreground tile layers (engine renders them, see RSDK/Web/MapViewer.cpp), a dimmed backdrop and
// the player as the game draws him, with a marker. Drag / arrows pan, wheel / +/- zoom, C recentres,
// M or Esc closes and resumes the game.
'use strict';

window.LiveMap = (() => {
  const CHUNK = 256, BACK_W = 424, BACK_H = 240;
  let open = false, busy = false, root, view, g, info, cache, player, playerBmp, playerMeta, backdrop;
  let buf = 0, sprBuf = 0, sprMeta = 0, backBuf = 0;
  const cam = { x: 0, y: 0, z: 0.5 };
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const M = () => window.Module;

  function alloc() {
    if (buf) return;
    buf = M()._malloc(CHUNK * CHUNK * 4);
    sprBuf = M()._malloc(512 * 240 * 4);
    sprMeta = M()._malloc(7 * 4);
    backBuf = M()._malloc(BACK_W * BACK_H * 4);
  }
  const pixels = (ptr, w, h) => new ImageData(new Uint8ClampedArray(M().HEAPU8.buffer, ptr, w * h * 4).slice(), w, h);

  function ui() {
    root = document.createElement('div');
    root.id = 'livemap';
    root.style.cssText = 'position:fixed;inset:0;z-index:40;background:#0b0b10;cursor:grab;touch-action:none';
    view = document.createElement('canvas');
    view.style.cssText = 'position:absolute;inset:0;width:100%;height:100%';
    const bar = document.createElement('div');
    bar.style.cssText = 'position:absolute;left:50%;bottom:16px;transform:translateX(-50%);padding:8px 14px;border-radius:999px;'
      + 'background:rgba(10,14,30,.82);color:#fff;font:600 13px/1.2 system-ui,sans-serif;pointer-events:none;white-space:nowrap';
    bar.textContent = 'Map · drag / arrows to pan · wheel / + − zoom · C centre · M or Esc to close';
    root.append(view, bar);
    document.body.appendChild(root);
    g = view.getContext('2d');
    let drag = null;
    root.addEventListener('pointerdown', (e) => { drag = { x: e.clientX, y: e.clientY }; root.setPointerCapture(e.pointerId); root.style.cursor = 'grabbing'; });
    root.addEventListener('pointermove', (e) => {
      if (!drag) return;
      cam.x -= (e.clientX - drag.x) / cam.z; cam.y -= (e.clientY - drag.y) / cam.z;
      drag = { x: e.clientX, y: e.clientY }; draw();
    });
    root.addEventListener('pointerup', () => { drag = null; root.style.cursor = 'grab'; });
    root.addEventListener('wheel', (e) => { e.preventDefault(); zoomAt(e.deltaY < 0 ? 1.25 : 0.8, e.clientX, e.clientY); }, { passive: false });
    addEventListener('resize', draw);
  }

  function zoomAt(f, sx = innerWidth / 2, sy = innerHeight / 2) {
    const wx = cam.x + sx / cam.z, wy = cam.y + sy / cam.z;
    cam.z = Math.min(2, Math.max(1 / 16, cam.z * f));
    cam.x = wx - sx / cam.z; cam.y = wy - sy / cam.z;
    draw();
  }
  function centre() { cam.x = player[0] - innerWidth / 2 / cam.z; cam.y = player[1] - innerHeight / 2 / cam.z; draw(); }

  // one chunk of a layer at mip level L (1 texel = 2^L world px), rendered by the engine, cached as a bitmap
  function chunk(layer, cx, cy, L) {
    const key = `${layer}:${L}:${cx}:${cy}`;
    if (cache.has(key)) return cache.get(key);
    if (L === 0) M()._web_map_render(layer, cx * CHUNK, cy * CHUNK, CHUNK, CHUNK, buf);
    else M()._web_map_render_mip(layer, (cx * CHUNK) << L, (cy * CHUNK) << L, CHUNK, CHUNK, L, buf);
    const img = pixels(buf, CHUNK, CHUNK);
    let any = false;
    for (let i = 3; i < img.data.length; i += 4) if (img.data[i]) { any = true; break; }
    if (!any) { cache.set(key, null); return null; }
    cache.set(key, 'pending');
    createImageBitmap(img).then((b) => { if (cache && cache.get(key) === 'pending') { cache.set(key, b); draw(); } else b.close(); });
    return 'pending';
  }

  function draw() {
    if (!open || !info) return;
    const dpr = devicePixelRatio || 1;
    view.width = Math.round(innerWidth * dpr); view.height = Math.round(innerHeight * dpr);
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.fillStyle = '#0b0b10'; g.fillRect(0, 0, view.width, view.height);
    if (backdrop) {
      const k = Math.max(view.width / BACK_W, view.height / BACK_H);
      g.imageSmoothingEnabled = true;
      g.drawImage(backdrop, (view.width - BACK_W * k) / 2, (view.height - BACK_H * k) / 2, BACK_W * k, BACK_H * k);
      g.fillStyle = 'rgba(11,11,16,0.5)'; g.fillRect(0, 0, view.width, view.height);
    }
    const s = cam.z * dpr;
    const L = Math.max(0, Math.min(5, Math.floor(Math.log2(1 / s) + 1e-6)));
    g.imageSmoothingEnabled = s * (1 << L) < 1;
    let budget = 24;
    for (const l of info.layers) {
      const size = CHUNK << L, offX = -cam.x * s, offY = -cam.y * s;
      const mx = Math.ceil((l.w * 16) / size) - 1, my = Math.ceil((l.h * 16) / size) - 1;
      const x0 = Math.max(0, Math.floor(-offX / s / size)), x1 = Math.min(mx, Math.floor((view.width - offX) / s / size));
      const y0 = Math.max(0, Math.floor(-offY / s / size)), y1 = Math.min(my, Math.floor((view.height - offY) / s / size));
      for (let cy = y0; cy <= y1; cy++)
        for (let cx = x0; cx <= x1; cx++) {
          const key = `${l.index}:${L}:${cx}:${cy}`;
          let c = cache.get(key);
          if (c === undefined) { if (budget-- <= 0) { requestAnimationFrame(draw); continue; } c = chunk(l.index, cx, cy, L); }
          if (!c || c === 'pending') continue;
          const dx0 = Math.round(offX + cx * size * s), dy0 = Math.round(offY + cy * size * s);
          g.drawImage(c, dx0, dy0, Math.round(offX + (cx + 1) * size * s) - dx0, Math.round(offY + (cy + 1) * size * s) - dy0);
        }
    }
    // player: the game's own sprite (at least ~24px tall on screen) + a pulsing ring so it is easy to spot
    const px = (player[0] - cam.x) * s, py = (player[1] - cam.y) * s;
    const t = performance.now() / 1000, r = (14 + 4 * Math.sin(t * 5)) * dpr;
    g.lineWidth = 3 * dpr; g.strokeStyle = '#ffd23f';
    g.beginPath(); g.arc(px, py, r + Math.max(0, 20 * s), 0, Math.PI * 2); g.stroke();
    if (playerBmp) {
      const k = Math.max(s, 0.75 * dpr);
      g.imageSmoothingEnabled = false;
      g.drawImage(playerBmp, px + playerMeta[0] * k, py + playerMeta[1] * k, playerMeta[2] * k, playerMeta[3] * k);
    } else {
      g.fillStyle = '#2f7bff'; g.beginPath(); g.arc(px, py, 6 * dpr, 0, Math.PI * 2); g.fill();
    }
    if (open) { cancelAnimationFrame(draw.raf); draw.raf = requestAnimationFrame(draw); }
  }

  async function show() {
    const Mod = M();
    if (!Mod || !Mod._web_map_available || !Mod._web_map_available()) return false;
    busy = true;
    const t0 = performance.now();
    while (!Mod._web_map_pause(1)) {
      if (performance.now() - t0 > 2000) { Mod._web_map_pause(0); busy = false; return false; }
      await sleep(16);
    }
    alloc();
    info = JSON.parse(Mod.UTF8ToString(Mod._web_map_info()));
    info.layers = info.layers.filter((l) => /^FG|^Foreground/i.test(l.name));
    if (!info.layers.length) info.layers = JSON.parse(Mod.UTF8ToString(Mod._web_map_info())).layers.slice(0, 1);
    info.layers.sort((a, b) => a.drawGroup - b.drawGroup);
    const pb = Mod._malloc(16);
    Mod._web_map_player(pb);
    player = Array.from(new Int32Array(Mod.HEAPU8.buffer, pb, 4));
    Mod._free(pb);
    cache = new Map();
    playerBmp = null; backdrop = null;
    if (player[3] && Mod._web_map_sprite(0, sprBuf, sprMeta, 0)) {
      playerMeta = Array.from(new Int32Array(Mod.HEAPU8.buffer, sprMeta, 7));
      playerBmp = await createImageBitmap(pixels(sprBuf, playerMeta[2], playerMeta[3]));
    }
    Mod._web_map_backdrop(player[0] - BACK_W / 2, player[1] - BACK_H / 2, BACK_W, BACK_H, backBuf);
    backdrop = await createImageBitmap(pixels(backBuf, BACK_W, BACK_H));
    if (!root) ui();
    root.style.display = '';
    open = true; busy = false;
    cam.z = 0.5;
    centre();
    return true;
  }

  function hide() {
    if (!open) return;
    open = false;
    cancelAnimationFrame(draw.raf);
    root.style.display = 'none';
    if (cache) for (const b of cache.values()) if (b && b !== 'pending') b.close();
    cache = null;
    if (playerBmp) playerBmp.close();
    if (backdrop) backdrop.close();
    playerBmp = backdrop = null;
    M()._web_map_pause(0);
  }

  // returns true if the key was used by the map
  function key(e) {
    if (!open) return false;
    const step = 120 / cam.z;
    switch (e.code) {
      case 'Escape': case 'KeyM': hide(); break;
      case 'ArrowLeft': cam.x -= step; break;
      case 'ArrowRight': cam.x += step; break;
      case 'ArrowUp': cam.y -= step; break;
      case 'ArrowDown': cam.y += step; break;
      case 'Equal': case 'NumpadAdd': zoomAt(1.25); break;
      case 'Minus': case 'NumpadSubtract': zoomAt(0.8); break;
      case 'KeyC': centre(); break;
      default: return true; // swallow everything else while the map is open
    }
    draw();
    return true;
  }

  return { show, hide, key, get open() { return open; }, get busy() { return busy; } };
})();
