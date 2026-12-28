// SPDX-License-Identifier: MIT
// sonicmania-mobile web loader.
// - The game data (Data.rsdk: picked by the player, or downloaded once from DATA_URL) is kept
//   in this browser's IndexedDB in 32 MB pieces (database "mania-data"): Chrome refuses single
//   IndexedDB values over ~127 MB, and Data.rsdk is ~200 MB. Saves and Settings.ini live in IDBFS
//   (mounted at /game), which skips Data.rsdk.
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
let ratio = params.get('ratio') || store.get('ratio', '43');
let zoom = Number(params.get('zoom') || store.get('zoom', '0'));
let wide = ratio === '169';
const portrait = isTouch && layoutMode === 'portrait';

document.body.classList.toggle('desktop', !isTouch);
document.body.classList.toggle('landscape', isTouch && !portrait);
document.documentElement.style.setProperty('--ar', wide ? '16 / 9' : '4 / 3');
const updVer = () => { $('ver').textContent = `build ${BUILD} · ${isTouch ? layoutMode : 'desktop'} · ${wide ? '16:9' : '4:3'} · zoom ${zoom}`; };
updVer();

const status = (t, ok) => { $('status').textContent = t; $('status').classList.toggle('ok', !!ok); console.log('[boot]', t); };
const show = (id, on) => { $(id).hidden = !on; };

let controls = null;
const bossHeld = () => !!(started && Module._web_boss_zoom_held && Module._web_boss_zoom_held());
const setSpeed = (sp) => { if (window.Module && Module._web_set_game_speed) Module._web_set_game_speed(sp); };
if (isTouch) {
  fetch(`layout.json?v=${BUILD}`).then((r) => r.json()).then((layout) => {
    controls = new TouchControls($('controls'), layout, !portrait, (m) => {
      if (window.Module && Module._web_set_touchpad) Module._web_set_touchpad(m);
    }, openSettings);
    controls.haptics = store.get('haptics', '1') === '1';
    controls.ffSpeed = Number(store.get('ffSpeed', '3'));
    controls.onSpeed = setSpeed;
    controls.zoomLevel = zoom;
    controls.onZoom = () => setZoom((zoom + 1) % 3);
    controls.onMap = () => { if (window.LiveMap && !LiveMap.busy) (LiveMap.open ? LiveMap.hide() : LiveMap.show()); };
    controls.onPocket = () => { if (started) Module._web_use_pocket(); };
    setInterval(() => { // the pocket button follows the game
      const held = started && Module._web_pocket_held && Module._web_menu_active() === 0 ? Module._web_pocket_held() : 0;
      if (held !== (controls.pocket || 0)) { controls.pocket = held; controls.draw(); }
    }, 100);
    setInterval(() => { // map button only lit in real levels
      const on = !!(started && Module._web_map_available && Module._web_map_available());
      const locked = bossHeld(); // a boss holds the zoom at the default: no zoom button
      if (on !== controls.mapEnabled || locked !== controls.zoomLocked) { controls.mapEnabled = on; controls.zoomLocked = locked; controls.draw(); }
    }, 400);
  }).catch((e) => console.error('layout.json', e));
  addEventListener('blur', () => controls && controls.release());
  document.addEventListener('visibilitychange', () => { if (document.hidden && controls) controls.release(); });
} else {
  // desktop hotkeys, caught before the game sees them:
  //   Tab / F (hold) fast-forward · Z cycle zoom · V toggle 4:3 / 16:9 (W is the game's Y button: swap)
  let ff = false;
  const ffSet = (on) => { if (on !== ff) { ff = on; setSpeed(on ? Number(store.get('ffSpeed', '3')) : 1); } };
  const typing = (e) => /^(INPUT|SELECT|TEXTAREA)$/.test(e.target.tagName);
  addEventListener('keydown', (e) => {
    if (typing(e)) return;
    const c = e.code;
    if (c === 'KeyR') { // record video (works with the map open too)
      e.preventDefault(); e.stopPropagation();
      if (!e.repeat && started && window.Recorder) Recorder.toggle();
      return;
    }
    if (window.LiveMap && LiveMap.open) { // map open: it gets every key, the game none
      e.preventDefault(); e.stopPropagation();
      if (!e.repeat) LiveMap.key(e);
      return;
    }
    if (c === 'KeyM') {
      e.preventDefault(); e.stopPropagation();
      if (!e.repeat && started && window.LiveMap && !LiveMap.busy) {
        ffSet(false);
        LiveMap.show().then((ok) => { if (!ok) toast('The map is only available in levels'); });
      }
      return;
    }
    if (c !== 'KeyF' && c !== 'Tab' && c !== 'KeyZ' && c !== 'KeyV') return;
    e.preventDefault();
    e.stopPropagation();
    if (c === 'KeyF' || c === 'Tab') ffSet(true);
    else if (!e.repeat && c === 'KeyZ') bossHeld() ? toast('No zoom out in boss fights (see Settings)') : setZoom((zoom + 1) % 3);
    else if (!e.repeat && c === 'KeyV') setRatio(wide ? '43' : '169');
  }, true);
  addEventListener('keyup', (e) => {
    if ((window.LiveMap && LiveMap.open) || e.code === 'KeyM' || e.code === 'KeyR') { e.stopPropagation(); return; }
    if (e.code === 'KeyF' || e.code === 'Tab') { e.preventDefault(); e.stopPropagation(); ffSet(false); }
    else if (e.code === 'KeyZ' || e.code === 'KeyV') e.stopPropagation();
  }, true);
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
  keepVolumes();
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
  // Plus content (Encore Mode, Mighty & Ray): read by the engine at start-up
  const plus = `plusContent=${store.get('plus', '1') === '1' ? 'y' : 'n'}`;
  if (/^plusContent=.*$/m.test(ini)) ini = ini.replace(/^plusContent=.*$/m, plus);
  else if (/\[Game\]\n/.test(ini)) ini = ini.replace('[Game]\n', `[Game]\n${plus}\n`);
  else ini = `[Game]\n${plus}\n\n` + ini;
  FS.writeFile(path, ini);
}

// ---- game data --------------------------------------------------------------------------------
// Data.rsdk is stored in pieces in its own database, never through IDBFS (see the top of this file)
const DATA_CHUNK = 32 << 20;
function dataDb() {
  return new Promise((resolve, reject) => {
    const q = indexedDB.open('mania-data', 1);
    q.onupgradeneeded = () => q.result.createObjectStore('chunks');
    q.onsuccess = () => resolve(q.result);
    q.onerror = () => reject(q.error);
  });
}
async function saveDataChunks(buf) {
  const db = await dataDb();
  try {
    await new Promise((resolve, reject) => {
      const tx = db.transaction('chunks', 'readwrite'), st = tx.objectStore('chunks');
      st.clear();
      const n = Math.ceil(buf.length / DATA_CHUNK);
      for (let i = 0; i < n; i++) st.put(buf.slice(i * DATA_CHUNK, (i + 1) * DATA_CHUNK), i);
      st.put({ size: buf.length, n }, 'meta'); // written last: a half-written set has no meta
      tx.oncomplete = resolve;
      tx.onerror = tx.onabort = () => reject(tx.error || new Error('could not store the game data'));
    });
  } finally { db.close(); }
}
async function loadDataChunks() {
  const db = await dataDb();
  try {
    return await new Promise((resolve, reject) => {
      const tx = db.transaction('chunks', 'readonly'), st = tx.objectStore('chunks');
      const mq = st.get('meta');
      mq.onsuccess = () => {
        const meta = mq.result;
        if (!meta) return resolve(null);
        const out = new Uint8Array(meta.size);
        let left = meta.n;
        for (let i = 0; i < meta.n; i++) {
          const r = st.get(i);
          r.onsuccess = () => {
            if (!r.result) return resolve(null);
            out.set(r.result, i * DATA_CHUNK);
            if (--left === 0) resolve(out);
          };
        }
      };
      tx.onerror = () => reject(tx.error);
    });
  } finally { db.close(); }
}
async function clearDataChunks() {
  const db = await dataDb();
  try {
    await new Promise((resolve) => { const tx = db.transaction('chunks', 'readwrite'); tx.objectStore('chunks').clear(); tx.oncomplete = tx.onerror = resolve; });
  } finally { db.close(); }
}
// keep Data.rsdk out of IDBFS syncs (an old copy stored there by an earlier version is moved over, then dropped)
function idbfsSkipData() {
  const I = Module.IDBFS;
  if (!I || I.smSkipData) return;
  const orig = I.getLocalSet;
  I.getLocalSet = (mount, cb) => orig(mount, (err, set) => {
    if (set && set.entries) for (const k of Object.keys(set.entries)) if (/\/Data\.rsdk$/.test(k)) delete set.entries[k];
    cb(err, set);
  });
  I.smSkipData = true;
}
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
  status('Saving to browser storage (one time)…');
  await saveDataChunks(buf);
  storeData(buf);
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
  idbfsSkipData();
  FS.mount(Module.IDBFS, {}, '/game');
  status('Opening local storage…');
  try { await syncfs(true); } catch (e) { console.warn('populate', e); }
  try {
    if (fileSize('/game/Data.rsdk') > 0) { // stored whole by an earlier version: move it to the piece store
      await saveDataChunks(FS.readFile('/game/Data.rsdk'));
      await persist(); // drops the old whole-file copy from IDBFS
    } else {
      status('Loading game data from browser storage…');
      const buf = await loadDataChunks();
      if (buf) storeData(buf);
    }
  } catch (e) { console.warn('game data store', e); }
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
    const buf = new Uint8Array(await file.arrayBuffer());
    status('Saving to browser storage (one time)…');
    await saveDataChunks(buf);
    storeData(buf);
    if (started) { location.href = location.pathname; return; } // engine has the old file open
    ready();
  } catch (err) {
    status(String(err.message || err));
    show('pick', true);
  }
});

let started = false;
// asked once: Plus content needs Sonic Mania Plus; saved, changeable in Settings
function askPlus() {
  if (store.get('plus', null) !== null) return Promise.resolve();
  return new Promise((resolve) => {
    const d = document.createElement('div');
    d.className = 'layer';
    d.style.cssText = 'position:fixed;inset:0;z-index:60;display:grid;place-items:center;background:rgba(5,8,20,.72);padding:16px';
    d.innerHTML = `<div style="max-width:420px;padding:22px;border-radius:18px;background:var(--card,#141a33);color:var(--fg,#fff);font:15px/1.45 var(--font,system-ui,sans-serif);box-shadow:0 20px 60px rgba(0,0,0,.5)">
      <h2 style="margin:0 0 8px;font-size:19px">Sonic Mania Plus content?</h2>
      <p style="margin:0 0 16px;opacity:.85">Encore Mode, Mighty and Ray are part of Sonic Mania Plus. Turn them on only if you own Plus. You can change this later in Settings.</p>
      <div style="display:flex;gap:10px;flex-wrap:wrap"><button class="btn" data-v="1">I own Plus: turn on</button><button class="btn secondary" data-v="0">Without Plus</button></div></div>`;
    d.addEventListener('click', (e) => {
      const v = e.target.closest('button') && e.target.closest('button').dataset.v;
      if (v === undefined) return;
      store.set('plus', v);
      d.remove();
      resolve();
    });
    document.body.appendChild(d);
  });
}
$('play').addEventListener('click', async () => {
  await askPlus();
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
  if (portrait && store.get('classicMenus', '0') !== '1') startMenuMode();
  $('canvas').focus();
  Module.callMain([]);
  applyOptions();
});

// ---- options the engine takes live ----------------------------------------------------------
// The volumes are percent and only stored once a slider has moved; until then the game's own level (Settings.ini) is kept.
const VOLUMES = { musicVol: 0, sfxVol: 1 }; // web_get_option ids
function volume(key) {
  if (started && Module._web_get_option) return Module._web_get_option(VOLUMES[key]);
  const own = store.get(key, null);
  if (own !== null) return Number(own);
  try { // set in the game's own options menu
    const m = Module.FS.readFile('/game/Settings.ini', { encoding: 'utf8' }).match(key === 'musicVol' ? /^streamVolume=([\d.]+)/m : /^sfxVolume=([\d.]+)/m);
    if (m) return Math.round(Number(m[1]) * 100);
  } catch {}
  return 100;
}
// the game's own options menu has volume sliders too: the last change counts
function keepVolumes() {
  if (!started || !Module._web_get_option) return;
  for (const k of Object.keys(VOLUMES)) if (store.get(k, null) !== null) store.set(k, String(volume(k)));
}
function applyOptions() {
  if (!started) return;
  const on = (k, d) => (store.get(k, d) === '1' ? 1 : 0);
  Module._web_set_loose_camera(on('loose', '0'));
  Module._web_set_jump_volume(Number(store.get('jumpVol', '100')));
  if (store.get('musicVol', null) !== null) Module._web_set_music_volume(Number(store.get('musicVol')));
  if (store.get('sfxVol', null) !== null) Module._web_set_sfx_volume(Number(store.get('sfxVol')));
  Module._web_set_boss_zoom(on('bossZoom', '0'));
  Module._web_set_no_flight_assist(on('flightAssist', '1') ? 0 : 1);
  Module._web_set_flight_cancel(on('flightCancel', '0'));
  Module._web_set_pocket(Number(store.get('pocket', '0')));
}

// ---- settings panel -------------------------------------------------------------------------
function openSettings() {
  if (controls) controls.release();
  keepVolumes(); // before an option is applied again
  $('set-layout').value = layoutMode;
  $('set-ratio').value = ratio;
  $('set-zoom').value = String(zoom);
  $('set-haptics').checked = store.get('haptics', '1') === '1';
  $('set-classic').checked = store.get('classicMenus', '0') === '1';
  $('set-introbg').value = introBg();
  $('set-loose').checked = store.get('loose', '0') === '1';
  $('set-jumpvol').value = store.get('jumpVol', '100');
  $('set-bosszoom').checked = store.get('bossZoom', '0') === '1';
  $('set-flightassist').checked = store.get('flightAssist', '1') === '1';
  $('set-pocket').value = store.get('pocket', '0');
  $('set-flightcancel').checked = store.get('flightCancel', '0') === '1';
  for (const k of Object.keys(VOLUMES)) { $('set-' + k.toLowerCase()).value = volume(k); showVolume(k); }
  $('set-plus').checked = store.get('plus', '1') === '1';
  $('set-record').textContent = window.Recorder && Recorder.recording ? 'Stop and save' : 'Start recording';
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
$('set-record').addEventListener('click', () => {
  if (!window.Recorder) return;
  if (Recorder.recording) Recorder.stop();
  else if (started) { closeSettings(); Recorder.start(); }
});
$('set-plus').addEventListener('change', (e) => reloadWith('plus', e.target.checked ? '1' : '0')); // engine reads it at start-up
for (const [id, key] of [['set-loose', 'loose'], ['set-bosszoom', 'bossZoom'], ['set-flightassist', 'flightAssist'], ['set-flightcancel', 'flightCancel']])
  $(id).addEventListener('change', (e) => { store.set(key, e.target.checked ? '1' : '0'); applyOptions(); });
$('set-pocket').addEventListener('change', (e) => { store.set('pocket', e.target.value); applyOptions(); });
$('set-jumpvol').addEventListener('change', (e) => { store.set('jumpVol', e.target.value); applyOptions(); });
function showVolume(key) { const id = key.toLowerCase(); $('val-' + id).textContent = `${$('set-' + id).value}%`; }
for (const key of Object.keys(VOLUMES))
  $('set-' + key.toLowerCase()).addEventListener('input', (e) => {
    store.set(key, e.target.value);
    showVolume(key);
    if (started) Module[key === 'musicVol' ? '_web_set_music_volume' : '_web_set_sfx_volume'](Number(e.target.value));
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
// classic menus: the original menus with the touch panel, as before the portrait touch menus (read at start-up)
$('set-classic').addEventListener('change', (e) => reloadWith('classicMenus', e.target.checked ? '1' : '0'));
$('set-introbg').addEventListener('change', (e) => { store.set('introBg', e.target.value); setIntroBg(); });
$('set-ratio').addEventListener('change', (e) => (isTouch ? reloadWith('ratio', e.target.value) : setRatio(e.target.value)));
// zoom and (desktop) screen shape change in place: the engine applies them on the next frame
async function saveView() { try { writeSettings(); await persist(); } catch {} }
function toast(msg) {
  let t = $('sm-toast');
  if (!t) {
    t = document.createElement('div'); t.id = 'sm-toast';
    t.style.cssText = 'position:fixed;left:50%;top:18px;transform:translateX(-50%);z-index:50;padding:8px 14px;border-radius:999px;'
      + 'background:rgba(10,14,30,.82);color:#fff;font:600 13px/1.2 system-ui,sans-serif;pointer-events:none;transition:opacity .3s';
    document.body.appendChild(t);
  }
  t.textContent = msg; t.style.opacity = '1';
  clearTimeout(toast.h); toast.h = setTimeout(() => (t.style.opacity = '0'), 1200);
}
function setZoom(z) {
  zoom = z;
  store.set('zoom', String(zoom));
  $('set-zoom').value = String(zoom);
  if (window.syncSegs) syncSegs();
  updVer();
  saveView();
  if (started && Module._web_set_zoom) Module._web_set_zoom([240, 288, 352][zoom] || 240);
  if (controls) { controls.zoomLevel = zoom; controls.draw(); }
  if (started) toast(['Zoom: default', 'Zoom 1', 'Zoom 2'][zoom] + (zoom && bossHeld() ? ', after the boss' : ''));
}
// ---- portrait touch menus ------------------------------------------------------------------
// The menu scene runs full screen in portrait (touch taps drive it, no touch panel). The engine is told the
// screen size (320 wide, height from the display shape) and the canvas size that fills the display; it
// switches to it in the menu scene and reports that through web_menu_active, which flips body.menu here.
// what fills the screen around the logos / title: sky (default), menu or bands (CSS in index.html)
function introBg() { const v = store.get('introBg', 'sky'); return ['sky', 'menu', 'bands'].includes(v) ? v : 'sky'; }
function setIntroBg() {
  for (const v of ['sky', 'menu', 'bands']) document.body.classList.toggle('bg-' + v, v === introBg());
}
setIntroBg();
const MENU_W = 320;
function menuScreen() {
  const app = $('app');
  const cw = app.clientWidth, ch = app.clientHeight;
  if (!cw || !ch || ch <= cw) { Module._web_set_menu_screen(0, 0, 0, 0); return; }
  const h = Math.min(800, Math.floor((MENU_W * ch) / cw / 16) * 16);
  Module._web_set_menu_screen(MENU_W, h, cw, ch); // CSS px: SDL scales by devicePixelRatio itself
}
function startMenuMode() {
  if (!Module._web_set_menu_screen) return;
  menuScreen();
  addEventListener('resize', menuScreen);
  // engine state: 0 level (touch panel), 1 menu (full screen), 2 logos / title (centred on the backdrop), 3 title video.
  // Start as the intro (no controls flash before the logos) until the engine first reports, or 15 s pass.
  let state = -1, startUntil = Date.now() + 15000;
  const apply = (st) => {
    state = st;
    document.body.classList.toggle('menu', st === 1);
    document.body.classList.toggle('intro', st === 2 || st === 3);
    document.body.classList.toggle('introvideo', st === 3); // the intro video: the bars go black and fade in again
    if (controls) { if (st) controls.release(); else controls.resize(); }
  };
  apply(2);
  document.body.classList.add('introhold'); // the backdrop stays black until the logos start
  setInterval(() => {
    let now = Module._web_menu_active() | 0;
    if (now) { startUntil = 0; document.body.classList.remove('introhold'); }
    else if (startUntil && Date.now() < startUntil) now = 2;
    if (now !== state) apply(now);
  }, 100);
}

function setRatio(r) {
  ratio = r; wide = r === '169';
  store.set('ratio', r);
  $('set-ratio').value = r;
  if (window.syncSegs) syncSegs();
  document.documentElement.style.setProperty('--ar', wide ? '16 / 9' : '4 / 3');
  updVer();
  saveView();
  if (started && Module._web_set_aspect) {
    const baseW = Math.round((240 * (wide ? 16 / 9 : 4 / 3)) / 4) * 4, scale = 4;
    Module._web_set_aspect(baseW, baseW * scale, 240 * scale);
  }
  if (started) toast(wide ? 'Screen: 16:9' : 'Screen: 4:3');
}
$('set-zoom').addEventListener('change', (e) => setZoom(Number(e.target.value)));
$('set-redownload').addEventListener('click', async () => {
  if (!DATA_URL) { $('file').click(); return; }
  if (started) { // engine has the file open: drop it and fetch again on the next load
    try { Module.FS.unlink('/game/Data.rsdk'); } catch {}
    await clearDataChunks().catch(() => {});
    location.href = location.pathname;
    return;
  }
  $('settings').classList.add('hidden');
  show('play', false);
  await ensureData(true);
});

init().catch((e) => status(`Startup failed: ${e.message || e}`));
