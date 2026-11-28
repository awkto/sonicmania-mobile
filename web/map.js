// sonicmania-mobile map viewer: boots the engine (muted, hidden), loads a scene on request and
// renders its tile layers in 256px chunks from the user's own Data.rsdk (stored in IDBFS by the
// game page). Nothing is fetched from the server except the engine itself.
'use strict';

const BUILD = '__BUILD__';
const $ = (id) => document.getElementById(id);
const CHUNK = 256;
const status = (t) => { $('status').textContent = t; };

let MFS, scenes = [], info = null, current = null;
let layerOn = {};               // layer index -> bool
let showObjs = true, showLabels = false, find = '';
const cache = new Map();        // "layer:cx:cy" -> ImageBitmap | 'pending' | null
let buf = 0;                    // wasm scratch buffer for one chunk
const cam = { x: 0, y: 0, z: 1 };   // world px at screen top-left, zoom (screen px per world px)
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

async function boot() {
  status('Loading engine…');
  await fsReady;
  MFS = Module.FS;
  MFS.mkdir('/game');
  MFS.mount(Module.IDBFS, {}, '/game');
  status('Opening local game data…');
  await syncfs(true);
  try { MFS.stat('/game/Data.rsdk'); } catch { $('gate').style.display = 'flex'; status('No Data.rsdk stored in this browser.'); return; }
  MFS.chdir('/game');
  Module.callMain([]);
  while (!Module._web_map_ready()) await sleep(100);
  Module._web_map_mute();
  scenes = JSON.parse(cstr(Module._web_map_scenes()));
  buf = Module._malloc(CHUNK * CHUNK * 4);
  fillScenePicker();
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

async function loadScene(cat, pos, keepCam) {
  const sc = scenes[cat].scenes[pos];
  status(`Loading ${sc.name} ${sc.id}…`);
  cache.clear();
  info = null;
  draw();
  Module._web_map_load(cat, pos);
  const t0 = performance.now();
  while (!Module._web_map_status()) {
    await sleep(50);
    if (performance.now() - t0 > 30000) { status('Scene load timed out.'); return; }
  }
  info = JSON.parse(cstr(Module._web_map_info()));
  current = { cat, pos, sc };
  // default: foreground layers on, everything else off
  layerOn = {};
  for (const l of info.layers) layerOn[l.index] = /^FG|^Foreground/i.test(l.name) || info.layers.length === 1;
  if (!Object.values(layerOn).some(Boolean) && info.layers.length) layerOn[info.layers[0].index] = true;
  buildLayerChips();
  if (keepCam) Object.assign(cam, keepCam.cam);
  else fitToView();
  const w = Math.max(...info.layers.map((l) => l.w)) * 16, h = Math.max(...info.layers.map((l) => l.h)) * 16;
  status(`${sc.name} ${sc.id} · ${w}×${h}px · ${info.layers.length} layers · ${info.objects.length} objects`);
  updateHash();
  draw();
}

function buildLayerChips() {
  const row = $('layers');
  row.innerHTML = '';
  for (const l of [...info.layers].sort((a, b) => a.drawGroup - b.drawGroup)) {
    const b = document.createElement('button');
    b.className = 'chip' + (layerOn[l.index] ? ' on' : '');
    b.textContent = l.name || `Layer ${l.index}`;
    b.title = `${l.w}×${l.h} tiles, draw group ${l.drawGroup}`;
    b.onclick = () => { layerOn[l.index] = !layerOn[l.index]; b.classList.toggle('on'); draw(); };
    row.appendChild(b);
  }
}

// ---- rendering ---------------------------------------------------------------------------------
function chunk(layer, cx, cy) {
  const key = `${layer}:${cx}:${cy}`;
  if (cache.has(key)) return cache.get(key);
  cache.set(key, 'pending');
  Module._web_map_render(layer, cx * CHUNK, cy * CHUNK, CHUNK, CHUNK, buf);
  const px = new Uint8ClampedArray(Module.HEAPU8.buffer, buf, CHUNK * CHUNK * 4).slice();
  let any = false;
  for (let i = 3; i < px.length; i += 4) if (px[i]) { any = true; break; }
  if (!any) { cache.set(key, null); return null; }
  createImageBitmap(new ImageData(px, CHUNK, CHUNK)).then((bmp) => { cache.set(key, bmp); scheduleDraw(); });
  return 'pending';
}

let drawQueued = false;
function scheduleDraw() { if (!drawQueued) { drawQueued = true; requestAnimationFrame(() => { drawQueued = false; draw(); }); } }

function resize() {
  const dpr = devicePixelRatio || 1;
  view.width = Math.round(innerWidth * dpr);
  view.height = Math.round(innerHeight * dpr);
  draw();
}

function draw() {
  const dpr = devicePixelRatio || 1;
  g.setTransform(1, 0, 0, 1, 0, 0);
  g.fillStyle = '#0b0b10';
  g.fillRect(0, 0, view.width, view.height);
  if (!info) return;
  const s = cam.z * dpr;
  g.setTransform(s, 0, 0, s, -cam.x * s, -cam.y * s);
  g.imageSmoothingEnabled = cam.z < 1;
  const vw = view.width / s, vh = view.height / s;
  const x0 = Math.floor(cam.x / CHUNK), y0 = Math.floor(cam.y / CHUNK);
  const x1 = Math.floor((cam.x + vw) / CHUNK), y1 = Math.floor((cam.y + vh) / CHUNK);
  let budget = 24; // chunks rendered per frame, keeps panning smooth
  for (const l of [...info.layers].sort((a, b) => a.drawGroup - b.drawGroup)) {
    if (!layerOn[l.index]) continue;
    const mx = Math.ceil((l.w * 16) / CHUNK) - 1, my = Math.ceil((l.h * 16) / CHUNK) - 1;
    for (let cy = Math.max(0, y0); cy <= Math.min(my, y1); cy++)
      for (let cx = Math.max(0, x0); cx <= Math.min(mx, x1); cx++) {
        const key = `${l.index}:${cx}:${cy}`;
        let c = cache.get(key);
        if (c === undefined) {
          if (budget-- <= 0) { scheduleDraw(); continue; }
          c = chunk(l.index, cx, cy);
        }
        if (c && c !== 'pending') g.drawImage(c, cx * CHUNK, cy * CHUNK);
      }
  }
  if (showObjs) drawObjects(s);
}

function colorFor(name) {
  let h = 0;
  for (const ch of name) h = (h * 31 + ch.charCodeAt(0)) >>> 0;
  return `hsl(${h % 360} 85% 60%)`;
}

function drawObjects(s) {
  if (cam.z < 0.12 && !find) return; // too dense to be useful when zoomed far out
  const r = 3.5 / cam.z;
  g.lineWidth = 1 / cam.z;
  g.font = `${11 / cam.z}px system-ui, sans-serif`;
  g.textBaseline = 'bottom';
  const q = find.toLowerCase();
  for (const [name, x, y] of info.objects) {
    const hit = q && name.toLowerCase().includes(q);
    if (q && !hit) continue;
    g.fillStyle = colorFor(name);
    g.strokeStyle = '#000';
    g.beginPath();
    g.arc(x, y, hit ? r * 1.6 : r, 0, Math.PI * 2);
    g.fill(); g.stroke();
    if ((showLabels && cam.z >= 0.75) || (hit && cam.z >= 0.35)) {
      g.fillStyle = '#fff';
      g.strokeStyle = 'rgba(0,0,0,.8)';
      g.lineWidth = 3 / cam.z;
      g.strokeText(name, x + r + 2 / cam.z, y);
      g.fillText(name, x + r + 2 / cam.z, y);
      g.lineWidth = 1 / cam.z;
    }
  }
}

function worldSize() {
  return {
    w: Math.max(...info.layers.filter((l) => layerOn[l.index]).map((l) => l.w * 16), 1),
    h: Math.max(...info.layers.filter((l) => layerOn[l.index]).map((l) => l.h * 16), 1),
  };
}

function fitToView() {
  const { w, h } = worldSize();
  const top = $('bar').offsetHeight;
  // open at a readable zoom near the act start
  // the leftmost ring is a good proxy for where an act starts
  const rings = info.objects.filter((o) => o[0] === 'Ring' && o[1] > 0).sort((a, b) => a[1] - b[1]);
  const start = rings[0] || info.objects.find((o) => o[1] > 0 && o[2] > 0);
  const [sx, sy] = start ? [start[1], start[2]] : [w / 2, h / 2];
  cam.z = Math.min(1, Math.max(0.5, innerWidth / w));
  cam.x = sx - innerWidth / cam.z / 2;
  cam.y = sy - (top + (innerHeight - top) / 2) / cam.z;
}

// ---- input: drag to pan, pinch / wheel to zoom ---------------------------------------------------
const ptrs = new Map();
let pinch = null;
view.addEventListener('pointerdown', (e) => { view.setPointerCapture(e.pointerId); ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); pinch = null; });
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

// ---- controls ------------------------------------------------------------------------------------
$('scene').addEventListener('change', (e) => { const [c, p] = e.target.value.split(':').map(Number); loadScene(c, p); });
$('objs').onclick = (e) => { showObjs = !showObjs; e.target.classList.toggle('on', showObjs); draw(); };
$('labels').onclick = (e) => { showLabels = !showLabels; e.target.classList.toggle('on', showLabels); draw(); };
$('find').addEventListener('input', (e) => { find = e.target.value.trim(); draw(); });
$('classes').onclick = (e) => {
  const list = $('list');
  if (list.style.display === 'block') { list.style.display = 'none'; e.target.classList.remove('on'); return; }
  if (!info) return;
  const counts = {};
  for (const [n] of info.objects) counts[n] = (counts[n] || 0) + 1;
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
window.__map = { cam, get info() { return info; }, get cache() { return cache; } };
