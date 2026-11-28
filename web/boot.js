// sonicmania-mobile web loader.
// - No game data is served: the player picks their own Data.rsdk once; it is kept in this
//   browser's IndexedDB (IDBFS mounted at /game) together with saves and Settings.ini.
// - Portrait: 4:3 canvas on top (engine renders 320x240), touch panel below.
//   Landscape (?layout=landscape or a wide window): 16:9 canvas, controls overlaid.
'use strict';

const BUILD = '__BUILD__';
const $ = (id) => document.getElementById(id);
const params = new URLSearchParams(location.search);
const store = { get: (k, d) => { try { const v = localStorage.getItem(k); return v === null ? d : v; } catch { return d; } },
                set: (k, v) => { try { localStorage.setItem(k, v); } catch {} } };
// default portrait; never follows device rotation (choose in settings)
const layoutMode = params.get('layout') || store.get('layout', 'portrait');
const isTouch = matchMedia('(pointer: coarse)').matches;
const portrait = layoutMode === 'portrait';

document.body.classList.toggle('landscape', !portrait);
if (!portrait && !isTouch && params.get('controls') !== '1') document.body.classList.add('nocontrols');
$('ver').textContent = `build ${BUILD} · ${layoutMode}`;

const status = (t) => { $('status').textContent = t; console.log('[boot]', t); };
const show = (id, on) => { $(id).hidden = !on; };

let controls = null;
fetch(`layout.json?v=${BUILD}`).then((r) => r.json()).then((layout) => {
  controls = new TouchControls($('controls'), layout, !portrait, (m) => {
    if (window.Module && Module._web_set_touchpad) Module._web_set_touchpad(m);
  }, openSettings);
  controls.haptics = store.get('haptics', '1') === '1';
  controls.ffSpeed = Number(store.get('ffSpeed', '3'));
  controls.onSpeed = (sp) => { if (window.Module && Module._web_set_game_speed) Module._web_set_game_speed(sp); };
}).catch((e) => console.error('layout.json', e));
addEventListener('blur', () => controls && controls.release());
document.addEventListener('visibilitychange', () => { if (document.hidden && controls) controls.release(); });

// ---- engine module ----------------------------------------------------------------------
let fsReady, fsReadyResolve;
fsReady = new Promise((r) => (fsReadyResolve = r));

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

function exists(path) {
  try { Module.FS.stat(path); return true; } catch { return false; }
}

// ---- Settings.ini: force the resolution this layout needs ---------------------------------
function writeSettings() {
  const FS = Module.FS;
  const video = portrait
    ? { pixWidth: 320, winWidth: 960, winHeight: 720 }
    : { pixWidth: 424, winWidth: 1272, winHeight: 720 };
  Object.assign(video, { windowed: 'y', border: 'n', exclusiveFS: 'n', vsync: 'n' });
  const path = '/game/Settings.ini';
  let ini = exists(path) ? FS.readFile(path, { encoding: 'utf8' }) : '';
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

// ---- boot flow ------------------------------------------------------------------------------
async function init() {
  status('Loading engine…');
  await fsReady;
  const FS = Module.FS;
  FS.mkdir('/game');
  FS.mount(Module.IDBFS, {}, '/game');
  status('Opening local storage…');
  try { await syncfs(true); } catch (e) { console.warn('populate', e); }

  if (exists('/game/Data.rsdk')) {
    const mb = (FS.stat('/game/Data.rsdk').size / 1048576).toFixed(0);
    status(`Data.rsdk ready (${mb} MB, stored in this browser).`);
    show('play', true); show('forget', true); show('pick', false);
  } else {
    status('');
    show('pick', true);
  }
}

$('file').addEventListener('change', async (e) => {
  const file = e.target.files[0];
  if (!file) return;
  try {
    show('pick', false); show('progress', true);
    status(`Reading ${file.name} (${(file.size / 1048576).toFixed(0)} MB)…`);
    const head = new Uint8Array(await file.slice(0, 6).arrayBuffer());
    if (String.fromCharCode(...head) !== 'RSDKv5') throw new Error('That is not an RSDKv5 Data.rsdk file.');
    const data = new Uint8Array(await file.arrayBuffer());
    Module.FS.writeFile('/game/Data.rsdk', data);
    status('Saving to browser storage (one time)…');
    await syncfs(false);
    if (navigator.storage && navigator.storage.persist) navigator.storage.persist();
    status('Stored. Ready to play.');
    show('play', true); show('forget', true);
  } catch (err) {
    status(String(err.message || err));
    show('pick', true);
  } finally {
    show('progress', false);
  }
});

$('forget').addEventListener('click', async () => {
  try { Module.FS.unlink('/game/Data.rsdk'); } catch {}
  await persist();
  status('Removed. Pick a Data.rsdk to play.');
  show('play', false); show('forget', false); show('pick', true);
});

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
  Module.callMain([]);
});

// ---- settings panel -------------------------------------------------------------------------
function openSettings() {
  if (controls) controls.release();
  $('set-layout').value = layoutMode;
  $('set-haptics').checked = store.get('haptics', '1') === '1';
  $('set-ff').value = store.get('ffSpeed', '3');
  $('settings').classList.remove('hidden');
}
$('set-close').addEventListener('click', () => $('settings').classList.add('hidden'));
$('set-haptics').addEventListener('change', (e) => {
  store.set('haptics', e.target.checked ? '1' : '0');
  if (controls) controls.haptics = e.target.checked;
});
$('set-ff').addEventListener('change', (e) => {
  store.set('ffSpeed', e.target.value);
  if (controls) { controls.ffSpeed = Number(e.target.value); controls.applySpeed(); controls.draw(); }
});
$('set-layout').addEventListener('change', async (e) => {
  store.set('layout', e.target.value);
  await persist();
  location.href = location.pathname; // reload in the new layout (saves are synced first)
});

init().catch((e) => status(`Startup failed: ${e.message || e}`));
