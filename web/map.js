// SPDX-License-Identifier: MIT
// sonicmania-mobile map viewer.
// Boots the engine hidden + muted, loads a scene on request, then (with the engine paused) renders:
//  - FG tile layers in 256px chunks, with box-filtered mip levels when zoomed out (LRU cached)
//  - a dimmed backdrop drawn by the engine's own parallax/layer code for the current view
//  - objects drawn by their own Draw callbacks ("stamps"), grouped and toggleable
// Everything comes from the user's own Data.rsdk stored in this browser by the game page (boot.js: in
// pieces in the database "mania-data"; earlier versions kept it in IDBFS); nothing is fetched from the
// server except the engine.
'use strict';

const BUILD = '__BUILD__';
const $ = (id) => document.getElementById(id);
const CHUNK = 256, MAX_BITMAPS = 160, BACK_W = 424, BACK_H = 240;
const status = (t) => { $('status').textContent = t; };

let MFS, scenes = [], info = null, current = null, groups = {};
let layerOn = {};
let showLabels = false, find = '';
const show = { backdrop: true, special: true, breakable: true, gimmicks: true, enemies: true, rings: true, logic: false };
const cache = new Map();   // "layer:L:cx:cy" -> ImageBitmap | 'pending' | null   (Map order = LRU)
let bitmapCount = 0, frameNo = 0, usedThisFrame = 0;
const lastUsed = new Map(); // key -> frameNo it was last drawn
const stamps = new Map();  // pixel hash -> ImageBitmap | 'pending'
let buf = 0, sprBuf = 0, sprMeta = 0, backBuf = 0;
let backdrop = null, backdropKey = '';
const cam = { x: 0, y: 0, z: 1 };   // world px at viewport top-left; zoom = CSS px per world px
const view = $('view'), g = view.getContext('2d');

// ---- engine ------------------------------------------------------------------------------------
let fsReadyResolve;
const fsReady = new Promise((r) => (fsReadyResolve = r));
window.Module = {
  canvas: $('engine'),
  print: () => {},
  printErr: (t) => console.warn(t),
  locateFile: (p) => `${p}?v=${BUILD}`,
  onRuntimeInitialized: () => fsReadyResolve(),
};
{
  const s = document.createElement('script');
  s.src = `RSDKv5U.js?v=${BUILD}`;
  document.body.appendChild(s);
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const syncfs = (pop) => new Promise((res, rej) => MFS.syncfs(pop, (e) => (e ? rej(e) : res())));
const cstr = (p) => Module.UTF8ToString(p);

// the pieces boot.js stored (saveDataChunks there), as one buffer; null = none, or a half-written set
function loadStoredData() {
  return new Promise((resolve, reject) => {
    const open = indexedDB.open('mania-data', 1);
    open.onupgradeneeded = () => open.result.createObjectStore('chunks'); // as boot.js makes it
    open.onerror = () => reject(open.error);
    open.onsuccess = () => {
      const db = open.result, done = (v) => { db.close(); resolve(v); };
      const tx = db.transaction('chunks', 'readonly'), st = tx.objectStore('chunks');
      tx.onerror = () => { db.close(); reject(tx.error); };
      st.get('meta').onsuccess = (e) => {
        const meta = e.target.result;
        if (!meta) return done(null);
        const out = new Uint8Array(meta.size);
        let left = meta.n, at = 0;
        for (let i = 0; i < meta.n; i++) {
          st.get(i).onsuccess = (ev) => { // in order: requests of one transaction are answered in turn
            const part = ev.target.result;
            if (!part) return done(null);
            out.set(part, at);
            at += part.length;
            if (--left === 0) done(at === meta.size ? out : null);
          };
        }
      };
    };
  });
}

async function boot() {
  status('Loading engine…');
  const gj = await fetch(`object-groups.json?v=${BUILD}`).then((r) => r.json()).catch(() => ({}));
  for (const k of Object.keys(gj)) groups[k] = new Set(gj[k]);
  await fsReady;
  MFS = Module.FS;
  MFS.mkdir('/game');
  MFS.mount(Module.IDBFS, {}, '/game');
  status('Opening local game data…');
  await syncfs(true);
  const stored = await loadStoredData().catch((e) => { console.warn('game data store', e); return null; });
  if (stored) {
    try { MFS.unlink('/game/Data.rsdk'); } catch {}
    const f = MFS.open('/game/Data.rsdk', 'w');
    MFS.write(f, stored, 0, stored.length, 0, true); // MEMFS takes the buffer: no second 200 MB copy
    MFS.close(f);
  }
  try { MFS.stat('/game/Data.rsdk'); } catch { $('gate').style.display = 'flex'; status('No Data.rsdk stored in this browser.'); return; }
  MFS.chdir('/game');
  Module.callMain([]);
  while (!Module._web_map_ready()) await sleep(100);
  Module._web_map_mute();
  scenes = JSON.parse(cstr(Module._web_map_scenes()));
  buf = Module._malloc(CHUNK * CHUNK * 4);
  sprBuf = Module._malloc(512 * 240 * 4);
  sprMeta = Module._malloc(7 * 4);
  backBuf = Module._malloc(BACK_W * BACK_H * 4);
  fillScenePicker();
  buildObjectChips();
  const want = parseHash();
  const first = want || firstStage();
  $('scene').value = `${first.cat}:${first.pos}`;
  await loadScene(first.cat, first.pos, want);
}

function firstStage() {
  for (let c = 0; c < scenes.length; c++) if (/mania mode/i.test(scenes[c].name)) return { cat: c, pos: 0 };
  return { cat: 0, pos: 0 };
}

function fillScenePicker() {
  const sel = $('scene');
  sel.innerHTML = '';
  scenes.forEach((cat, c) => {
    if (!cat.scenes.length) return;
    const og = document.createElement('optgroup');
    og.label = cat.name;
    cat.scenes.forEach((s) => {
      const o = document.createElement('option');
      o.value = `${c}:${s.pos}`;
      o.textContent = `${s.name}${s.id ? ' — ' + s.id : ''}`;
      og.appendChild(o);
    });
    sel.appendChild(og);
  });
}

function clearCaches() {
  for (const v of cache.values()) if (v && v !== 'pending') v.close();
  cache.clear();
  lastUsed.clear();
  bitmapCount = 0;
  for (const b of stamps.values()) if (b && b !== 'pending') b.close();
  stamps.clear();
  if (backdrop) backdrop.close();
  backdrop = null;
  backdropKey = '';
}

async function loadScene(cat, pos, keepCam) {
  const sc = scenes[cat].scenes[pos];
  status(`Loading ${sc.name} ${sc.id}…`);
  clearCaches();
  info = null;
  draw();
  Module._web_map_load(cat, pos);
  const t0 = performance.now();
  while (!Module._web_map_status()) {
    await sleep(50);
    if (performance.now() - t0 > 30000) { status('Scene load timed out.'); return; }
  }
  const loaded = JSON.parse(cstr(Module._web_map_info()));
  // objects arrive as [name, x, y, slot, drawGroup, visible]
  loaded.objects = loaded.objects
    .map(([name, x, y, slot, drawGroup, visible]) => ({ name, x, y, slot, drawGroup, visible, group: groupOf(name, drawGroup), stamp: null }))
    .filter((o) => o.group !== 'hidden');
  for (const l of loaded.layers) l.fg = /^FG|^Foreground/i.test(l.name);
  info = loaded;
  current = { cat, pos, sc };
  layerOn = {};
  for (const l of info.layers) layerOn[l.index] = l.fg || info.layers.length === 1;
  if (!info.layers.some((l) => layerOn[l.index]) && info.layers.length) layerOn[info.layers[0].index] = true;
  buildLayerChips();
  if (keepCam && keepCam.cam) Object.assign(cam, keepCam.cam);
  else fitToView();
  const { w, h } = worldSize();
  const startObj = info.objects.filter((o) => o.name === 'Ring' && o.x > 0).sort((a, b) => a.x - b.x)[0];
  renderBackdrop(startObj ? startObj.x : w / 2, startObj ? startObj.y : h / 2);
  status(`${sc.name} ${sc.id} · ${w}×${h}px · drawing objects…`);
  updateHash();
  draw();
  await captureStamps(info);
  if (info && current.sc === sc) {
    const counts = {};
    for (const o of info.objects) counts[o.group] = (counts[o.group] || 0) + 1;
    status(`${sc.name} ${sc.id} · ${w}×${h}px · ${counts.special || 0} special rings · ${counts.breakable || 0} breakables · ${counts.enemies || 0} enemies`);
  }
}

function groupOf(name, drawGroup) {
  if (groups.hidden && groups.hidden.has(name)) return 'hidden';
  if (drawGroup >= 14) return 'hidden'; // HUD-level / screen-space objects
  if (groups.special && groups.special.has(name)) return 'special';
  if (groups.rings && groups.rings.has(name)) return 'rings';
  if (groups.enemies && groups.enemies.has(name)) return 'enemies';
  if ((groups.breakable && groups.breakable.has(name)) || /Breakable|Collapsing|Crumbl/.test(name)) return 'breakable';
  return 'gimmicks'; // becomes 'logic' if it draws nothing
}

function buildLayerChips() {
  const row = $('layers');
  row.innerHTML = '';
  const bg = document.createElement('button');
  bg.className = 'chip' + (show.backdrop ? ' on' : '');
  bg.textContent = 'Backdrop';
  bg.onclick = () => { show.backdrop = !show.backdrop; bg.classList.toggle('on', show.backdrop); draw(); };
  row.appendChild(bg);
  for (const l of [...info.layers].sort((a, b) => a.drawGroup - b.drawGroup)) {
    const b = document.createElement('button');
    b.className = 'chip' + (layerOn[l.index] ? ' on' : '');
    b.textContent = l.name || `Layer ${l.index}`;
    b.title = `${l.w}×${l.h} tiles, draw group ${l.drawGroup}`;
    b.onclick = () => { layerOn[l.index] = !layerOn[l.index]; b.classList.toggle('on'); draw(); };
    row.appendChild(b);
  }
}

function buildObjectChips() {
  const row = $('objrow');
  const labels = { special: 'Special rings', breakable: 'Breakables', gimmicks: 'Gimmicks', enemies: 'Enemies', rings: 'Rings', logic: 'Logic' };
  for (const k of Object.keys(labels)) {
    const b = document.createElement('button');
    b.className = 'chip' + (show[k] ? ' on' : '');
    b.textContent = labels[k];
    b.onclick = () => { show[k] = !show[k]; b.classList.toggle('on', show[k]); draw(); };
    row.appendChild(b);
  }
}

// ---- object stamps: each entity drawn alone by its own Draw callback, deduped by pixel hash -------
async function captureStamps(forInfo) {
  let i = 0;
  const objs = forInfo.objects;
  while (i < objs.length) {
    if (info !== forInfo) return;
    const t0 = performance.now();
    while (i < objs.length && performance.now() - t0 < 8) {
      const o = objs[i++];
      if (!Module._web_map_sprite(o.slot, sprBuf, sprMeta, 0)) {
        if (o.group === 'gimmicks') o.group = 'logic';
        continue;
      }
      const [ox, oy, w, h, hash] = new Int32Array(Module.HEAPU8.buffer, sprMeta, 7);
      const key = `${hash}:${w}x${h}`;
      o.stamp = { key, ox, oy, w, h };
      if (!stamps.has(key)) {
        stamps.set(key, 'pending');
        const px = new Uint8ClampedArray(Module.HEAPU8.buffer, sprBuf, w * h * 4).slice();
        createImageBitmap(new ImageData(px, w, h), { premultiplyAlpha: 'premultiply' }).then((bmp) => {
          if (info === forInfo) { stamps.set(key, bmp); scheduleDraw(); } else bmp.close();
        });
      }
    }
    scheduleDraw();
    await sleep(0);
  }
}

// ---- tile chunks (LRU) -------------------------------------------------------------------------------
function touch(key, v) { cache.delete(key); cache.set(key, v); }
// LRU eviction that never drops a chunk drawn in the current frame (that caused flicker when zoomed
// out: more chunks were visible than the cap, so visible ones were evicted and re-rendered in a loop)
function evict() {
  const cap = Math.max(MAX_BITMAPS, usedThisFrame * 2);
  if (bitmapCount <= cap) return;
  for (const [k, v] of cache) {
    if (bitmapCount <= cap * 0.8) break;
    if (lastUsed.get(k) === frameNo) continue;
    if (v && v !== 'pending') { v.close(); bitmapCount--; }
    cache.delete(k);
    lastUsed.delete(k);
  }
}
function chunk(layer, cx, cy, L) {
  const key = `${layer}:${L}:${cx}:${cy}`;
  cache.set(key, 'pending');
  if (L === 0) Module._web_map_render(layer, cx * CHUNK, cy * CHUNK, CHUNK, CHUNK, buf);
  else Module._web_map_render_mip(layer, (cx * CHUNK) << L, (cy * CHUNK) << L, CHUNK, CHUNK, L, buf);
  const px = new Uint8ClampedArray(Module.HEAPU8.buffer, buf, CHUNK * CHUNK * 4).slice();
  let any = false;
  for (let i = 3; i < px.length; i += 4) if (px[i]) { any = true; break; }
  if (!any) { cache.set(key, null); return null; }
  createImageBitmap(new ImageData(px, CHUNK, CHUNK)).then((bmp) => {
    if (cache.get(key) === 'pending') { cache.set(key, bmp); bitmapCount++; scheduleDraw(); } else bmp.close();
  });
  return 'pending';
}

// ---- backdrop: one still image per scene, drawn by the engine's own BG layer code at the act start,
// then stretched behind the viewport and dimmed (static: it does not follow the camera)
function renderBackdrop(wx, wy) {
  const camX = Math.round(wx - BACK_W / 2), camY = Math.round(wy - BACK_H / 2);
  Module._web_map_backdrop(camX, camY, BACK_W, BACK_H, backBuf);
  const px = new Uint8ClampedArray(Module.HEAPU8.buffer, backBuf, BACK_W * BACK_H * 4).slice();
  createImageBitmap(new ImageData(px, BACK_W, BACK_H)).then((bmp) => {
    if (backdrop) backdrop.close();
    backdrop = bmp;
    scheduleDraw();
  });
}

// ---- rendering ---------------------------------------------------------------------------------------
let drawQueued = false;
function scheduleDraw() { if (!drawQueued) { drawQueued = true; requestAnimationFrame(() => { drawQueued = false; draw(); }); } }

function resize() {
  const dpr = devicePixelRatio || 1;
  view.width = Math.round(innerWidth * dpr);
  view.height = Math.round(innerHeight * dpr);
  view.style.width = innerWidth + 'px';   // a canvas otherwise sizes itself from its width/height attributes
  view.style.height = innerHeight + 'px';
  draw();
}

let budget = 0;
function draw() {
  const dpr = devicePixelRatio || 1;
  g.setTransform(1, 0, 0, 1, 0, 0);
  g.fillStyle = '#0b0b10';
  g.fillRect(0, 0, view.width, view.height);
  if (!info) return;
  const s = cam.z * dpr; // device px per world px

  if (show.backdrop) {
    if (backdrop) {
      const k = Math.max(view.width / BACK_W, view.height / BACK_H);
      g.imageSmoothingEnabled = true;
      g.drawImage(backdrop, (view.width - BACK_W * k) / 2, (view.height - BACK_H * k) / 2, BACK_W * k, BACK_H * k);
      g.fillStyle = 'rgba(11,11,16,0.45)';
      g.fillRect(0, 0, view.width, view.height);
    }
  }

  // tile layers: mip level L so each chunk texel is about one device px; integer-snapped rects (no seams)
  const L = Math.max(0, Math.min(5, Math.floor(Math.log2(1 / s) + 1e-6)));
  g.imageSmoothingEnabled = s * (1 << L) < 1;
  g.imageSmoothingQuality = 'high';
  budget = 24;
  frameNo++;
  usedThisFrame = 0;
  for (const l of [...info.layers].sort((a, b) => a.drawGroup - b.drawGroup)) {
    if (layerOn[l.index]) drawLayer(l, s, L);
  }
  evict();
  drawObjects(s);
}

function drawLayer(l, s, L) {
  const size = CHUNK << L, lw = l.w * 16, lh = l.h * 16;
  const offX = -cam.x * s, offY = -cam.y * s;
  const mx = Math.ceil(lw / size) - 1, my = Math.ceil(lh / size) - 1;
  const x0 = Math.max(0, Math.floor(-offX / s / size)), x1 = Math.min(mx, Math.floor((view.width - offX) / s / size));
  const y0 = Math.max(0, Math.floor(-offY / s / size)), y1 = Math.min(my, Math.floor((view.height - offY) / s / size));
  for (let cy = y0; cy <= y1; cy++)
    for (let cx = x0; cx <= x1; cx++) {
      const key = `${l.index}:${L}:${cx}:${cy}`;
      let c = cache.get(key);
      lastUsed.set(key, frameNo);
      usedThisFrame++;
      if (c === undefined) {
        if (budget-- <= 0) { scheduleDraw(); continue; }
        c = chunk(l.index, cx, cy, L);
      } else if (c && c !== 'pending') touch(key, c);
      if (c && c !== 'pending') {
        const dx0 = Math.round(offX + cx * size * s), dy0 = Math.round(offY + cy * size * s);
        const dx1 = Math.round(offX + (cx + 1) * size * s), dy1 = Math.round(offY + (cy + 1) * size * s);
        g.drawImage(c, dx0, dy0, dx1 - dx0, dy1 - dy0);
      }
    }
}

// the first captured normal Ring sprite, reused (enlarged) for special rings
function ringStamp() {
  for (const o of info.objects) {
    if (o.name === 'Ring' && o.stamp) {
      const b = stamps.get(o.stamp.key);
      if (b && b !== 'pending') return o.stamp;
    }
  }
  return null;
}

function colorFor(name) {
  let h = 0;
  for (const ch of name) h = (h * 31 + ch.charCodeAt(0)) >>> 0;
  return `hsl(${h % 360} 85% 60%)`;
}

function drawObjects(s) {
  g.setTransform(s, 0, 0, s, -cam.x * s, -cam.y * s);
  const z = cam.z, q = find.toLowerCase();
  const vx0 = cam.x - 128, vy0 = cam.y - 128, vx1 = cam.x + innerWidth / z + 128, vy1 = cam.y + innerHeight / z + 128;
  const labelled = [];
  for (const o of info.objects) {
    const hit = q && o.name.toLowerCase().includes(q);
    if (q && !hit) continue;
    if (!hit && !show[o.group]) continue;
    if (o.x < vx0 || o.x > vx1 || o.y < vy0 || o.y > vy1) continue;
    const st = o.stamp, bmp = st && stamps.get(st.key);
    const hasBmp = bmp && bmp !== 'pending';
    if (hasBmp) {
      g.imageSmoothingEnabled = s < 1;
      g.drawImage(bmp, o.x + st.ox, o.y + st.oy);
    }
    if (o.group === 'breakable') {
      const bx = st ? o.x + st.ox : o.x - 16, by = st ? o.y + st.oy : o.y - 16, bw = st ? st.w : 32, bh = st ? st.h : 32;
      g.fillStyle = 'rgba(255,150,40,.22)';
      g.fillRect(bx, by, bw, bh);
      g.setLineDash([6 / z, 4 / z]);
      g.lineWidth = 2 / z;
      g.strokeStyle = 'rgba(255,150,40,.95)';
      g.strokeRect(bx, by, bw, bh);
      g.setLineDash([]);
    } else if (o.group === 'special') {
      // special rings only appear in game when approached: draw a normal ring sprite, enlarged
      // (and kept readable when zoomed out)
      const ring = ringStamp();
      const k = Math.max(2.5, 0.6 / z);
      if (ring) {
        const bmpR = stamps.get(ring.key);
        g.imageSmoothingEnabled = false;
        g.drawImage(bmpR, o.x - (ring.w * k) / 2, o.y - (ring.h * k) / 2, ring.w * k, ring.h * k);
      } else {
        g.lineWidth = 6; g.strokeStyle = 'rgba(255,215,64,.95)';
        g.beginPath(); g.arc(o.x, o.y, 20 * k / 2.5, 0, Math.PI * 2); g.stroke();
      }
      if (z >= 0.2) labelled.push([o, 'Special Ring']);
    } else if (!hasBmp) {
      g.fillStyle = colorFor(o.name);
      g.strokeStyle = '#000';
      g.lineWidth = 1 / z;
      g.beginPath(); g.arc(o.x, o.y, (hit ? 5 : 3.5) / z, 0, Math.PI * 2); g.fill(); g.stroke();
    }
    if (hit) {
      g.strokeStyle = '#fff'; g.lineWidth = 2 / z;
      const r = st ? Math.max(st.w, st.h) / 2 + 4 : 10 / z;
      g.strokeRect(o.x - r, o.y - r, r * 2, r * 2);
    }
    if ((showLabels && z >= 0.75) || (hit && z >= 0.35)) labelled.push([o, o.name]);
  }
  g.font = `${12 / z}px system-ui, sans-serif`;
  g.textBaseline = 'bottom';
  for (const [o, text] of labelled) {
    g.fillStyle = '#fff';
    g.strokeStyle = 'rgba(0,0,0,.85)';
    g.lineWidth = 3 / z;
    const tx = o.x + 14 / z, ty = o.y - 14 / z;
    g.strokeText(text, tx, ty);
    g.fillText(text, tx, ty);
  }
}

function worldSize() {
  const on = info.layers.filter((l) => layerOn[l.index]);
  const ls = on.length ? on : info.layers;
  return { w: Math.max(...ls.map((l) => l.w * 16), 1), h: Math.max(...ls.map((l) => l.h * 16), 1) };
}

function fitToView() {
  const { w, h } = worldSize();
  const top = $('bar').offsetHeight;
  // open at a readable zoom near the act start (leftmost ring is a good proxy)
  const rings = info.objects.filter((o) => o.name === 'Ring' && o.x > 0).sort((a, b) => a.x - b.x);
  const start = rings[0] || info.objects.find((o) => o.x > 0 && o.y > 0);
  const [sx, sy] = start ? [start.x, start.y] : [w / 2, h / 2];
  cam.z = Math.min(1, Math.max(0.5, innerWidth / w));
  cam.x = sx - innerWidth / cam.z / 3;
  cam.y = sy - (top + (innerHeight - top) / 2) / cam.z;
}

// ---- input: drag to pan, pinch / wheel to zoom ---------------------------------------------------------
const ptrs = new Map();
view.addEventListener('pointerdown', (e) => { view.setPointerCapture(e.pointerId); ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); });
view.addEventListener('pointermove', (e) => {
  const p = ptrs.get(e.pointerId);
  if (!p) return;
  if (ptrs.size === 1) {
    cam.x -= (e.clientX - p.x) / cam.z;
    cam.y -= (e.clientY - p.y) / cam.z;
  } else if (ptrs.size === 2) {
    const [a, b] = [...ptrs.values()];
    const d0 = Math.hypot(a.x - b.x, a.y - b.y);
    p.x = e.clientX; p.y = e.clientY;
    const [a2, b2] = [...ptrs.values()];
    const d1 = Math.hypot(a2.x - b2.x, a2.y - b2.y);
    if (d0 > 0) zoomAt((a2.x + b2.x) / 2, (a2.y + b2.y) / 2, d1 / d0);
  }
  p.x = e.clientX; p.y = e.clientY;
  scheduleDraw();
});
const up = (e) => { ptrs.delete(e.pointerId); updateHash(); };
view.addEventListener('pointerup', up);
view.addEventListener('pointercancel', up);
view.addEventListener('wheel', (e) => { e.preventDefault(); zoomAt(e.clientX, e.clientY, Math.exp(-e.deltaY * 0.0015)); scheduleDraw(); updateHash(); }, { passive: false });
view.addEventListener('dblclick', (e) => { zoomAt(e.clientX, e.clientY, 2); scheduleDraw(); });

function zoomAt(sx, sy, f) {
  const wx = cam.x + sx / cam.z, wy = cam.y + sy / cam.z;
  cam.z = Math.min(8, Math.max(0.02, cam.z * f));
  cam.x = wx - sx / cam.z;
  cam.y = wy - sy / cam.z;
}

// ---- controls -------------------------------------------------------------------------------------------
$('scene').addEventListener('change', (e) => { const [c, p] = e.target.value.split(':').map(Number); loadScene(c, p); });
$('labels').onclick = (e) => { showLabels = !showLabels; e.target.classList.toggle('on', showLabels); draw(); };
$('find').addEventListener('input', (e) => { find = e.target.value.trim(); draw(); });
$('classes').onclick = (e) => {
  const list = $('list');
  if (list.style.display === 'block') { list.style.display = 'none'; e.target.classList.remove('on'); return; }
  if (!info) return;
  const counts = {};
  for (const o of info.objects) counts[o.name] = (counts[o.name] || 0) + 1;
  list.innerHTML = '';
  for (const [n, k] of Object.entries(counts).sort((a, b) => b[1] - a[1])) {
    const d = document.createElement('div');
    d.innerHTML = `${n || '(unnamed)'}<span>${k}</span>`;
    if (n === find) d.className = 'sel';
    d.onclick = () => { find = n === find ? '' : n; $('find').value = find; list.style.display = 'none'; e.target.classList.remove('on'); draw(); };
    list.appendChild(d);
  }
  list.style.top = `${$('bar').offsetHeight + 6}px`;
  list.style.display = 'block';
  e.target.classList.add('on');
};

// #cat/pos/x/y/zoom keeps the view when reloading or sharing feedback
function updateHash() {
  if (!current) return;
  history.replaceState(null, '', `#${current.cat}/${current.pos}/${Math.round(cam.x)}/${Math.round(cam.y)}/${cam.z.toFixed(3)}`);
}
function parseHash() {
  const m = location.hash.slice(1).split('/').map(Number);
  if (m.length < 2 || m.some(isNaN) || !scenes[m[0]] || !scenes[m[0]].scenes[m[1]]) return null;
  const r = { cat: m[0], pos: m[1] };
  if (m.length >= 5) r.cam = { x: m[2], y: m[3], z: m[4] };
  return r;
}

addEventListener('resize', resize);
resize();
boot().catch((e) => { console.error(e); status(`Failed: ${e.message || e}`); });

// debug handle for automated tests
window.__map = { cam, get info() { return info; }, cache, stamps, show };
