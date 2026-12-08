/* Hydro Draw Studio Renderer v0.1.0
 * Plays the native Runtime's @@HYDRO_DRAW_FRAME@@ protocol in a Studio canvas.
 * It wraps only HydroRuntime.run and does not touch editor input handlers.
 */
(() => {
  "use strict";
  if (window.__HYDRO_DRAW_RENDERER_V010__) return;
  window.__HYDRO_DRAW_RENDERER_V010__ = true;

  const MARKER = "@@HYDRO_DRAW_FRAME@@";
  const ROOT_ID = "hydro-draw-preview-v010";
  let root = null;
  let canvas = null;
  let stage = null;
  let context = null;
  let frames = [];
  let index = 0;
  let playing = false;
  let raf = 0;
  let lastTime = 0;
  let carry = 0;
  let resizeObserver = null;

  const styleText = `
    #${ROOT_ID} { position:fixed; inset:0; z-index:2147483000; display:none;
      align-items:center; justify-content:center; padding:14px;
      background:rgba(4,8,16,.88); color:#e9f4ff; font:13px system-ui,sans-serif; }
    #${ROOT_ID}.open { display:flex; }
    #${ROOT_ID} .hd-window { width:min(1100px,100%); height:min(90vh,850px);
      display:flex; flex-direction:column; overflow:hidden; border:1px solid #2e5267;
      border-radius:13px; background:#0c1420; box-shadow:0 22px 90px #000c; }
    #${ROOT_ID} .hd-head,#${ROOT_ID} .hd-foot { display:flex; align-items:center;
      justify-content:space-between; gap:8px; padding:10px 12px; background:#142333; }
    #${ROOT_ID} .hd-head { border-bottom:1px solid #263b50; }
    #${ROOT_ID} .hd-foot { border-top:1px solid #263b50; flex-wrap:wrap; }
    #${ROOT_ID} .hd-title { min-width:0; overflow:hidden; text-overflow:ellipsis;
      white-space:nowrap; color:#77ddff; font-weight:750; letter-spacing:.2px; }
    #${ROOT_ID} .hd-actions { display:flex; gap:6px; flex-wrap:wrap; }
    #${ROOT_ID} button { border:1px solid #36536b; border-radius:7px; padding:7px 10px;
      background:#213448; color:#eaf7ff; font:600 12px system-ui,sans-serif; }
    #${ROOT_ID} button:active { background:#31516c; }
    #${ROOT_ID} .hd-stage { position:relative; flex:1; min-height:0; display:flex;
      align-items:center; justify-content:center; overflow:hidden; padding:10px;
      background:radial-gradient(ellipse at center,#14263a 0%,#08111d 72%); }
    #${ROOT_ID} canvas { display:block; max-width:100%; max-height:100%; width:auto; height:auto;
      object-fit:contain; box-shadow:0 8px 35px #0009; }
    #${ROOT_ID} .hd-progress { display:flex; align-items:center; gap:9px; flex:1 1 210px; }
    #${ROOT_ID} input[type=range] { min-width:70px; flex:1; accent-color:#27c6f4; }
    #${ROOT_ID} .hd-meta { color:#a8bfd2; font-variant-numeric:tabular-nums; white-space:nowrap; }
    @media(max-width:520px) { #${ROOT_ID}{padding:5px} #${ROOT_ID} .hd-window{height:96vh;border-radius:8px}
      #${ROOT_ID} .hd-head,#${ROOT_ID} .hd-foot{padding:8px} #${ROOT_ID} button{padding:7px 8px} }
  `;

  function addStyles() {
    if (document.getElementById("hydro-draw-renderer-style-v010")) return;
    const style = document.createElement("style");
    style.id = "hydro-draw-renderer-style-v010";
    style.textContent = styleText;
    document.head.appendChild(style);
  }

  function createWindow() {
    if (root) return;
    addStyles();
    root = document.createElement("div");
    root.id = ROOT_ID;
    root.innerHTML = `
      <section class="hd-window" role="dialog" aria-label="Hydro Draw Preview">
        <header class="hd-head">
          <div class="hd-title">Hydro Draw Preview</div>
          <div class="hd-actions">
            <button type="button" data-hd="fullscreen">Fullscreen</button>
            <button type="button" data-hd="close">Close</button>
          </div>
        </header>
        <div class="hd-stage"><canvas aria-label="Hydro Draw Canvas"></canvas></div>
        <footer class="hd-foot">
          <div class="hd-actions">
            <button type="button" data-hd="play">Pause</button>
            <button type="button" data-hd="replay">Replay</button>
          </div>
          <div class="hd-progress">
            <input type="range" min="0" max="0" value="0" step="1" data-hd="seek" aria-label="Animation frame">
            <span class="hd-meta" data-hd="counter">0 / 0</span>
          </div>
          <span class="hd-meta" data-hd="fps">— FPS</span>
        </footer>
      </section>`;
    document.body.appendChild(root);
    canvas = root.querySelector("canvas");
    stage = root.querySelector(".hd-stage");
    context = canvas.getContext("2d", {alpha:false, desynchronized:true});
    root.addEventListener("click", event => {
      const action = event.target?.getAttribute?.("data-hd");
      if (!action) return;
      if (action === "close") close();
      if (action === "play") togglePlayback();
      if (action === "replay") replay();
      if (action === "fullscreen") {
        const target = root.querySelector(".hd-window");
        if (document.fullscreenElement) document.exitFullscreen?.();
        else target.requestFullscreen?.();
      }
    });
    root.querySelector('[data-hd="seek"]').addEventListener("input", event => {
      pause();
      index = Math.max(0, Math.min(frames.length - 1, Number(event.target.value) || 0));
      drawCurrent();
    });
    if (typeof ResizeObserver !== "undefined") {
      resizeObserver = new ResizeObserver(() => drawCurrent());
      resizeObserver.observe(stage);
    } else {
      window.addEventListener("resize", drawCurrent, {passive:true});
    }
  }

  function validColor(value, fallback="#000000") {
    return typeof value === "string" && /^#[0-9a-f]{6}([0-9a-f]{2})?$/i.test(value) ? value : fallback;
  }

  function drawFrame(frame) {
    if (!context || !canvas || !stage || !frame) return;
    const w = Math.max(1, Math.min(8192, Number(frame.width) || 800));
    const h = Math.max(1, Math.min(8192, Number(frame.height) || 600));
    const requestedDpr = Math.max(1, Math.min(3, window.devicePixelRatio || 1));
    const dpr = Math.max(0.5, Math.min(requestedDpr, Math.sqrt(6000000 / (w * h))));
    const box = stage.getBoundingClientRect();
    const fit = Math.max(.01, Math.min((box.width - 20) / w, (box.height - 20) / h));
    const cssW = Math.max(1, Math.floor(w * fit));
    const cssH = Math.max(1, Math.floor(h * fit));
    const pxW = Math.max(1, Math.floor(w * dpr));
    const pxH = Math.max(1, Math.floor(h * dpr));
    if (canvas.width !== pxW || canvas.height !== pxH) {
      canvas.width = pxW;
      canvas.height = pxH;
    }
    canvas.style.width = cssW + "px";
    canvas.style.height = cssH + "px";
    context.setTransform(dpr, 0, 0, dpr, 0, 0);
    context.fillStyle = validColor(frame.background, "#080d1c");
    context.fillRect(0, 0, w, h);

    for (const cmd of Array.isArray(frame.commands) ? frame.commands : []) {
      const c = validColor(cmd.color, "#00d9ff");
      context.fillStyle = c;
      context.strokeStyle = c;
      switch (cmd.type) {
        case "rect":
          context.fillRect(Number(cmd.x)||0, Number(cmd.y)||0, Number(cmd.w)||0, Number(cmd.h)||0);
          break;
        case "circle":
          context.beginPath();
          context.arc(Number(cmd.x)||0, Number(cmd.y)||0, Math.max(0, Number(cmd.r)||0), 0, Math.PI*2);
          context.fill();
          break;
        case "line":
          context.lineWidth = Math.max(1, Number(cmd.thickness)||2);
          context.lineCap = "round";
          context.beginPath();
          context.moveTo(Number(cmd.x1)||0, Number(cmd.y1)||0);
          context.lineTo(Number(cmd.x2)||0, Number(cmd.y2)||0);
          context.stroke();
          break;
        case "pixel":
          context.fillRect(Math.round(Number(cmd.x)||0), Math.round(Number(cmd.y)||0), 1, 1);
          break;
        case "text": {
          const size = Math.max(1, Math.min(512, Number(cmd.size)||24));
          context.font = `600 ${size}px system-ui, sans-serif`;
          context.textBaseline = "top";
          context.fillText(String(cmd.value ?? ""), Number(cmd.x)||0, Number(cmd.y)||0);
          break;
        }
      }
    }
  }

  function updateInfo() {
    if (!root || !frames.length) return;
    const f = frames[index] || frames[0];
    root.querySelector(".hd-title").textContent = f.title || "Hydro Draw Preview";
    root.querySelector('[data-hd="counter"]').textContent = `${index + 1} / ${frames.length}`;
    root.querySelector('[data-hd="fps"]').textContent = `${Number(f.fps)||60} FPS`;
    const seek = root.querySelector('[data-hd="seek"]');
    seek.max = String(Math.max(0, frames.length - 1));
    seek.value = String(index);
    root.querySelector('[data-hd="play"]').textContent = playing ? "Pause" : "Play";
  }

  function drawCurrent() {
    if (!frames.length) return;
    drawFrame(frames[index]);
    updateInfo();
  }

  function pause() {
    playing = false;
    if (raf) cancelAnimationFrame(raf);
    raf = 0;
    lastTime = 0;
    carry = 0;
    updateInfo();
  }

  function tick(time) {
    if (!playing || !frames.length) return;
    if (!lastTime) lastTime = time;
    carry += Math.min(250, time - lastTime);
    lastTime = time;
    const rate = Math.max(1, Math.min(120, Number(frames[index]?.fps) || 60));
    const interval = 1000 / rate;
    while (carry >= interval && index < frames.length - 1) {
      carry -= interval;
      index += 1;
    }
    drawCurrent();
    if (index >= frames.length - 1) pause();
    else raf = requestAnimationFrame(tick);
  }

  function play() {
    if (!frames.length) return;
    if (index >= frames.length - 1) index = 0;
    playing = true;
    lastTime = typeof performance !== "undefined" ? performance.now() : 0;
    carry = 0;
    updateInfo();
    raf = requestAnimationFrame(tick);
  }

  function togglePlayback() { playing ? pause() : play(); }
  function replay() { pause(); index = 0; drawCurrent(); play(); }
  function close() {
    pause();
    if (root) root.classList.remove("open");
  }

  function showFrames(items) {
    if (!Array.isArray(items) || !items.length) return;
    frames = items.slice(0, 100000);
    index = 0;
    createWindow();
    root.classList.add("open");
    drawCurrent();
    play();
  }

  function cleanOutput(value, found, seen = new WeakSet()) {
    if (typeof value === "string") {
      const kept = [];
      for (const line of value.split(/\r?\n/)) {
        const at = line.indexOf(MARKER);
        if (at < 0) { kept.push(line); continue; }
        const payload = line.slice(at + MARKER.length).trim();
        try {
          const frame = JSON.parse(payload);
          const key = `${frame.index}:${payload}`;
          if (!found.keys.has(key)) { found.keys.add(key); found.frames.push(frame); }
        } catch (error) {
          kept.push("[Hydro Draw] Invalid frame data: " + error.message);
        }
      }
      return kept.join("\n");
    }
    if (!value || typeof value !== "object") return value;
    if (seen.has(value)) return value;
    seen.add(value);
    if (value instanceof Error) {
      const copy = new Error(String(cleanOutput(value.message || "Runtime error", found, seen)));
      copy.name = value.name || "Error";
      if (value.stack) copy.stack = String(cleanOutput(value.stack, found, seen));
      for (const key of Object.keys(value)) copy[key] = cleanOutput(value[key], found, seen);
      return copy;
    }
    if (Array.isArray(value)) return value.map(item => cleanOutput(item, found, seen));
    const copy = {...value};
    for (const key of Object.keys(copy)) copy[key] = cleanOutput(copy[key], found, seen);
    return copy;
  }

  function attach(runtime) {
    if (!runtime || typeof runtime.run !== "function" || runtime.run.__hydroDrawWrapped) return;
    const original = runtime.run;
    const wrapped = async function (...args) {
      const found = {frames:[], keys:new Set()};
      try {
        const result = await original.apply(this, args);
        const cleaned = cleanOutput(result, found);
        if (found.frames.length) showFrames(found.frames);
        return cleaned;
      } catch (error) {
        const cleaned = cleanOutput(error, found);
        if (found.frames.length) showFrames(found.frames);
        throw cleaned;
      }
    };
    Object.defineProperty(wrapped, "__hydroDrawWrapped", {value:true});
    try {
      runtime.run = wrapped;
      if (runtime.run !== wrapped) console.warn("Hydro Draw could not wrap a read-only Runtime.run function");
    } catch (error) {
      console.warn("Hydro Draw could not attach to Runtime.run:", error);
    }
  }

  let currentRuntime = window.HydroRuntime;
  try {
    Object.defineProperty(window, "HydroRuntime", {
      configurable:true,
      enumerable:true,
      get() { return currentRuntime; },
      set(value) { currentRuntime = value; attach(value); }
    });
  } catch (_) {
    // A non-configurable bridge property is still supported when already present.
  }
  attach(currentRuntime);
  window.HydroDraw = {showFrames, close, version:"0.1.0"};
  console.log("Hydro Draw Renderer v0.1.0 READY");
})();
