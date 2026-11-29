// SPDX-License-Identifier: MIT
// Gameplay recorder for the web build: composites everything visible (game canvas, touch controls,
// in-game map overlay) into one canvas, adds the game's audio and records it with MediaRecorder.
// Saves an .mp4 where the browser can encode it (Chrome), otherwise .webm.
'use strict';

// The game canvas is WebGL: keep its drawing buffer so it can be copied after the frame is shown.
(() => {
  const get = HTMLCanvasElement.prototype.getContext;
  HTMLCanvasElement.prototype.getContext = function (type, attrs) {
    if (this.id === 'canvas' && /webgl/.test(type)) attrs = Object.assign({}, attrs, { preserveDrawingBuffer: true });
    return get.call(this, type, attrs);
  };
})();

window.Recorder = (() => {
  let rec = null, chunks = [], comp, g, raf = 0, audioDest = null, mime = '', t0 = 0, badge;
  let capture = false, track = null, frames = 0;

  const pickMime = () => ['video/mp4;codecs=avc1.640028,mp4a.40.2', 'video/mp4;codecs=avc1,mp4a', 'video/mp4',
    'video/webm;codecs=vp9,opus', 'video/webm;codecs=vp8,opus', 'video/webm']
    .find((m) => window.MediaRecorder && MediaRecorder.isTypeSupported(m)) || '';

  // game audio: SDL plays through a ScriptProcessor node on its own AudioContext; tap it
  function audioTrack() {
    try {
      const sdl = window.Module && Module.SDL2;
      const ctx = sdl && sdl.audioContext, node = sdl && sdl.audio && sdl.audio.scriptProcessorNode;
      if (!ctx || !node) return null;
      if (!audioDest) { audioDest = ctx.createMediaStreamDestination(); node.connect(audioDest); }
      return audioDest.stream.getAudioTracks()[0] || null;
    } catch { return null; }
  }

  function paint() {
    const dpr = devicePixelRatio || 1;
    const W = comp.width, H = comp.height, k = W / (innerWidth * dpr);
    g.fillStyle = '#000';
    g.fillRect(0, 0, W, H);
    for (const el of document.querySelectorAll('#canvas, #controls, #livemap canvas')) {
      if (!el.width || !el.height) continue;
      const r = el.getBoundingClientRect();
      if (!r.width || !r.height || getComputedStyle(el).visibility === 'hidden') continue;
      if (el.closest('#livemap') && el.closest('#livemap').style.display === 'none') continue;
      g.imageSmoothingEnabled = el.id !== 'canvas'; // keep game pixels crisp
      try { g.drawImage(el, r.left * dpr * k, r.top * dpr * k, r.width * dpr * k, r.height * dpr * k); } catch {}
    }
    frames++;
    if (badge) badge.textContent = `● REC ${fmt(capture ? frames / 60 : (performance.now() - t0) / 1000)}`;
  }
  function frame() { paint(); raf = requestAnimationFrame(frame); }
  const fmt = (s) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

  // opts.capture: frame-exact capture for making videos on slow machines. The game advances one frame per
  // display refresh and every game frame becomes one video frame (retime to 60 fps afterwards); no audio.
  function start(opts = {}) {
    if (rec) return false;
    capture = !!opts.capture;
    frames = 0;
    mime = pickMime();
    if (!mime) { alert('This browser cannot record video.'); return false; }
    const dpr = devicePixelRatio || 1;
    // output size: the window at device resolution, capped to ~1080p on the long side, even numbers
    let w = innerWidth * dpr, h = innerHeight * dpr;
    const cap = 1920 / Math.max(w, h);
    if (cap < 1) { w *= cap; h *= cap; }
    comp = document.createElement('canvas');
    comp.width = Math.round(w / 2) * 2; comp.height = Math.round(h / 2) * 2;
    g = comp.getContext('2d');
    let stream;
    if (capture) {
      stream = comp.captureStream(0);
      track = stream.getVideoTracks()[0];
      Module.onSMFrame = () => { paint(); track.requestFrame(); };
      Module._web_set_capture(1);
    } else {
      frame();
      stream = comp.captureStream(60);
      const a = audioTrack();
      if (a) stream.addTrack(a);
    }
    chunks = [];
    rec = new MediaRecorder(stream, { mimeType: mime, videoBitsPerSecond: 10_000_000, audioBitsPerSecond: 160_000 });
    rec.ondataavailable = (e) => { if (e.data.size) chunks.push(e.data); };
    rec.start(1000);
    t0 = performance.now();
    badge = document.createElement('div');
    badge.style.cssText = 'position:fixed;left:12px;top:12px;z-index:70;padding:6px 12px;border-radius:999px;background:rgba(200,20,40,.88);'
      + 'color:#fff;font:700 13px/1.2 system-ui,sans-serif;cursor:pointer;user-select:none';
    badge.title = 'Stop recording';
    badge.addEventListener('click', () => stop());
    document.body.appendChild(badge);
    return true;
  }

  // resolves with the recording as a Blob (and downloads it unless {download:false})
  function stop(opts = {}) {
    if (!rec) return Promise.resolve(null);
    return new Promise((resolve) => {
      if (capture) { Module._web_set_capture(0); Module.onSMFrame = null; }
      rec.onstop = () => {
        cancelAnimationFrame(raf);
        if (badge) badge.remove();
        badge = null;
        const blob = new Blob(chunks, { type: mime.split(';')[0] });
        rec = null; chunks = [];
        if (opts.download !== false) {
          const a = document.createElement('a');
          a.href = URL.createObjectURL(blob);
          a.download = `mania-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.${mime.startsWith('video/mp4') ? 'mp4' : 'webm'}`;
          document.body.appendChild(a); a.click(); a.remove();
          setTimeout(() => URL.revokeObjectURL(a.href), 60000);
        }
        resolve(blob);
      };
      rec.stop();
    });
  }

  return { start, stop, toggle: () => (rec ? stop() : start()), get recording() { return !!rec; }, get frames() { return frames; } };
})();
