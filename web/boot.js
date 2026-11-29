// sonicmania-mobile web loader.
// - The game data (data/Data.rsdk, served by this site) is downloaded once and kept
//   in this browser's IndexedDB (IDBFS mounted at /game) together with saves and Settings.ini.
//   A newer file on the server (different size) is fetched again automatically.
// - Screen ratio 4:3 (engine 320x240) or 16:9 (424x240), chosen in settings.
// - Touch devices: portrait = game on top + touch panel below; landscape = controls overlaid.
// - Desktop (mouse/keyboard): no touch controls, game letterboxed in the window, gear top right.
'use strict';

const BUILD = '__BUILD__';
const DATA_URL = '__DATA_URL__'; // '' = no hosted data (GitHub Pages): the player picks their own Data.rsdk
const $ = (id) => document.getElementById(id);
const params = new URLSearchParams(location.search);
const store = { get: (k, d) => { try { const v = localStorage.getItem(k); return v === null ? d : v; } catch { return d; } },
                set: (k, v) => { try { localStorage.setItem(k, v); } catch {} } };
// /mobile/ = touch layout (on-screen controls); / = desktop layout (keyboard/gamepad, no touch controls)
const isTouch = window.SM_MOBILE === true;
// default portrait; never follows device rotation (choose in settings)
const layoutMode = params.get('layout') || store.get('layout', 'portrait');
const ratio = params.get('ratio') || store.get('ratio', '43');
let zoom = Number(params.get('zoom') || store.get('zoom', '0'));
const wide = ratio === '169';
const portrait = isTouch && layoutMode === 'portrait';

document.body.classList.toggle('desktop', !isTouch);
document.body.classList.toggle('landscape', isTouch && !portrait);
document.documentElement.style.setProperty('--ar', wide ? '16 / 9' : '4 / 3');
$('ver').textContent = `build ${BUILD} · ${isTouch ? layoutMode : 'desktop'} · ${wide ? '16:9' : '4:3'} · zoom ${zoom}`;

const status = (t, ok) => { $('status').textContent = t; $('status').classList.toggle('ok', !!ok); console.log('[boot]', t); };
const show = (id, on) => { $(id).hidden = !on; };

let controls = null;
const setSpeed = (sp) => { if (window.Module && Module._web_set_game_speed) Module._web_set_game_speed(sp); };
if (isTouch) {
  fetch(`layout.json?v=${BUILD}`).then((r) => r.json()).then((layout) => {
    controls = new TouchControls($('controls'), layout, !portrait, (m) => {
      if (window.Module && Module._web_set_touchpad) Module._web_set_touchpad(m);
    }, openSettings);
    controls.haptics = store.get('haptics', '1') === '1';
    controls.ffSpeed = Number(store.get('ffSpeed', '3'));
    controls.onSpeed = setSpeed;
  }).catch((e) => console.error('layout.json', e));
  addEventListener('blur', () => controls && controls.release());
  document.addEventListener('visibilitychange', () => { if (document.hidden && controls) controls.release(); });
} else {
  // desktop: hold F to fast-forward (F is not bound by the default keyboard map)
  let ff = false;
  const ffSet = (on) => { if (on !== ff) { ff = on; setSpeed(on ? Number(store.get('ffSpeed', '3')) : 1); } };
  addEventListener('keydown', (e) => { if (e.code === 'KeyF' && !e.repeat) ffSet(true); }, true);
  addEventListener('keyup', (e) => { if (e.code === 'KeyF') ffSet(false); }, true);
  addEventListener('blur', () => ffSet(false));
  $('gear').addEventListener('click', () => { openSettings(); $('gear').blur(); });
}

// ---- engine module ----------------------------------------------------------------------
let fsReadyResolve;
const fsReady = new Promise((r) => (fsReadyResolve = r));

window.Module = {
  canvas: $('canvas'),
  print: (t) => console.log(t),
  printErr: (t) => console.warn(t),
  locateFile: (p) => `${p}?v=${BUILD}`,
  onRuntimeInitialized: () => fsReadyResolve(),
};
{
  const s = document.createElement('script');
  s.src = `RSDKv5U.js?v=${BUILD}`;
  s.onerror = () => status('Failed to load the engine.');
  document.body.appendChild(s);
}

let syncing = false;
function syncfs(populate) {
  return new Promise((resolve, reject) => {
    Module.FS.syncfs(populate, (err) => (err ? reject(err) : resolve()));
  });
}
async function persist() {
  if (syncing) return;
  syncing = true;
  try { await syncfs(false); } catch (e) { console.warn('syncfs', e); } finally { syncing = false; }
}

function fileSize(path) {
  try { return Module.FS.stat(path).size; } catch { return -1; }
}
const MB = (n) => (n / 1048576).toFixed(0);

// ---- Settings.ini: force the resolution this layout needs ---------------------------------
function writeSettings() {
  const FS = Module.FS;
  // zoom: 0 = original 240 lines, 1 = 288, 2 = 352 (sees more of the level)
  const lines = [240, 288, 352][zoom] || 240;
  const pixWidth = (Math.round((lines * (wide ? 16 / 9 : 4 / 3)) / 4) * 4) | 0;
  const scale = !isTouch ? 4 : 3; // desktop: larger output buffer so the upscale stays sharp
  const video = { pixWidth, pixHeight: lines, maxPixWidth: pixWidth,
    winWidth: Math.round((pixWidth * scale * 240) / lines), winHeight: Math.round((lines * scale * 240) / lines) };
  Object.assign(video, { windowed: 'y', border: 'n', exclusiveFS: 'n', vsync: 'n' });
  const path = '/game/Settings.ini';
  let ini = fileSize(path) >= 0 ? FS.readFile(path, { encoding: 'utf8' }) : '';
  if (!/\[Video\]/.test(ini)) {
    ini = '; Retro Engine Config File\n\n[Game]\nlanguage=0\n\n[Video]\nshaderSupport=y\nscreenShader=0\n\n'
      + '[Audio]\nstreamsEnabled=y\nstreamVolume=1.000000\nsfxVolume=1.000000\n' + ini;
  }
  for (const [k, v] of Object.entries(video)) {
    const re = new RegExp(`^${k}=.*$`, 'm');
    ini = re.test(ini) ? ini.replace(re, `${k}=${v}`) : ini.replace('[Video]\n', `[Video]\n${k}=${v}\n`);
  }
  FS.writeFile(path, ini);
}

// ---- game data --------------------------------------------------------------------------------
function storeData(buf) {
  const FS = Module.FS;
  try { FS.unlink('/game/Data.rsdk'); } catch {}
  const st = FS.open('/game/Data.rsdk', 'w');
  FS.write(st, buf, 0, buf.length, 0, true); // MEMFS takes ownership: no second 200 MB copy
  FS.close(st);
}

async function serverSize() {
  try {
    const r = await fetch(DATA_URL, { method: 'HEAD', cache: 'no-store' });
    if (!r.ok) return -1;
    return Number(r.headers.get('content-length') || -1);
  } catch { return -1; }
}

async function download(expected) {
  const r = await fetch(DATA_URL, { cache: 'no-store' });
  if (!r.ok) throw new Error(`game data download failed (HTTP ${r.status})`);
  const total = Number(r.headers.get('content-length')) || expected;
  if (!(total > 0)) throw new Error('game data download failed (no size)');
  const buf = new Uint8Array(total);
  const reader = r.body.getReader();
  let got = 0, last = 0;
  show('progress', true);
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    if (got + value.length > total) throw new Error('game data larger than announced');
    buf.set(value, got);
    got += value.length;
    const now = performance.now();
    if (now - last > 150) {
      last = now;
      $('progress').value = got / total;
      status(`Downloading game data… ${MB(got)} / ${MB(total)} MB (one time)`);
    }
  }
  if (got !== total) throw new Error(`game data download incomplete (${MB(got)} of ${MB(total)} MB)`);
  if (String.fromCharCode(...buf.subarray(0, 6)) !== 'RSDKv5') throw new Error('downloaded file is not a Data.rsdk');
  storeData(buf);
  status('Saving to browser storage (one time)…');
  await syncfs(false);
  if (navigator.storage && navigator.storage.persist) navigator.storage.persist();
  show('progress', false);
}

function ready() {
  status(`Ready to play · game data ${MB(fileSize('/game/Data.rsdk'))} MB stored in this browser`, true);
  show('play', true); show('pick', false);
}

async function ensureData(force) {
  const have = fileSize('/game/Data.rsdk');
  if (!DATA_URL) { // bring-your-own data build
    if (have > 0 && !force) return ready();
    status('Choose the Data.rsdk from your own copy of Sonic Mania Plus. It stays in this browser, so you only do this once.');
    $('pick').classList.remove('secondary');
    $('pick').firstChild.textContent = 'Choose Data.rsdk';
    show('pick', true);
    return;
  }
  const want = await serverSize();
  if (!force && have > 0 && (want < 0 || want === have)) return ready();
  if (want < 0 && have <= 0) {
    status('Could not reach the game data on this site. You can load your own Data.rsdk instead.');
    show('pick', true);
    return;
  }
  try {
    await download(want);
    ready();
  } catch (e) {
    show('progress', false);
    status(String(e.message || e));
    if (fileSize('/game/Data.rsdk') > 0) show('play', true);
    show('pick', true);
  }
}

// ---- boot flow ------------------------------------------------------------------------------
async function init() {
  status('Loading engine…');
  await fsReady;
  const FS = Module.FS;
  FS.mkdir('/game');
  FS.mount(Module.IDBFS, {}, '/game');
  status('Opening local storage…');
  try { await syncfs(true); } catch (e) { console.warn('populate', e); }
  await ensureData(false);
}

$('file').addEventListener('change', async (e) => {
  const file = e.target.files[0];
  if (!file) return;
  try {
    show('pick', false); show('play', false);
    status(`Reading ${file.name} (${MB(file.size)} MB)…`);
    const head = new Uint8Array(await file.slice(0, 6).arrayBuffer());
    if (String.fromCharCode(...head) !== 'RSDKv5') throw new Error('That is not an RSDKv5 Data.rsdk file.');
    storeData(new Uint8Array(await file.arrayBuffer()));
    status('Saving to browser storage (one time)…');
    await syncfs(false);
    if (started) { location.href = location.pathname; return; } // engine has the old file open
    ready();
  } catch (err) {
    status(String(err.message || err));
    show('pick', true);
  }
});

let started = false;
$('play').addEventListener('click', async () => {
  $('overlay').classList.add('hidden');
  if (isTouch) {
    try { await document.documentElement.requestFullscreen({ navigationUI: 'hide' }); } catch {}
    try { await screen.orientation.lock(portrait ? 'portrait' : 'landscape'); } catch {}
  }
  try { if (navigator.wakeLock) await navigator.wakeLock.request('screen'); } catch {}
  if (controls) controls.resize();
  writeSettings();
  Module.FS.chdir('/game');
  setInterval(persist, 10000);
  document.addEventListener('visibilitychange', () => { if (document.hidden) persist(); });
  addEventListener('pagehide', persist);
  started = true;
  document.body.classList.add('playing');
  $('canvas').focus();
  Module.callMain([]);
});

// ---- settings panel -------------------------------------------------------------------------
function openSettings() {
  if (controls) controls.release();
  $('set-layout').value = layoutMode;
  $('set-ratio').value = ratio;
  $('set-zoom').value = String(zoom);
  $('set-haptics').checked = store.get('haptics', '1') === '1';
  $('set-ff').value = store.get('ffSpeed', '3');
  if (window.syncSegs) syncSegs();
  $('settings').classList.remove('hidden');
}
const closeSettings = () => { $('settings').classList.add('hidden'); if (started) $('canvas').focus(); };
$('set-close').addEventListener('click', closeSettings);
$('set-x').addEventListener('click', closeSettings);
$('open-settings').addEventListener('click', openSettings);
if (!DATA_URL) $('set-redownload').textContent = 'Replace Data.rsdk';
$('set-haptics').addEventListener('change', (e) => {
  store.set('haptics', e.target.checked ? '1' : '0');
  if (controls) controls.haptics = e.target.checked;
});
$('set-ff').addEventListener('change', (e) => {
  store.set('ffSpeed', e.target.value);
  if (controls) { controls.ffSpeed = Number(e.target.value); controls.applySpeed(); controls.draw(); }
});
async function reloadWith(key, value) {
  store.set(key, value);
  await persist();
  location.href = location.pathname; // reload in the new layout (saves are synced first)
}
$('set-layout').addEventListener('change', (e) => reloadWith('layout', e.target.value));
$('set-ratio').addEventListener('change', (e) => reloadWith('ratio', e.target.value));
$('set-zoom').addEventListener('change', async (e) => {
  // zoom changes in place: the engine picks it up on the next frame (levels only; menus stay 240)
  zoom = Number(e.target.value);
  store.set('zoom', String(zoom));
  $('ver').textContent = `build ${BUILD} · ${isTouch ? layoutMode : 'desktop'} · ${wide ? '16:9' : '4:3'} · zoom ${zoom}`;
  try { writeSettings(); await persist(); } catch {}
  if (started && Module._web_set_zoom) Module._web_set_zoom([240, 288, 352][zoom] || 240);
});
$('set-redownload').addEventListener('click', async () => {
  if (!DATA_URL) { $('file').click(); return; }
  if (started) { // engine has the file open: drop it and fetch again on the next load
    try { Module.FS.unlink('/game/Data.rsdk'); } catch {}
    await persist();
    location.href = location.pathname;
    return;
  }
  $('settings').classList.add('hidden');
  show('play', false);
  await ensureData(true);
});

init().catch((e) => status(`Startup failed: ${e.message || e}`));
