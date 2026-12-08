/* Hydro Studio -> Android JNI or local Hydro Runtime server */
(() => {
  "use strict";
  if (window.HydroRuntime?.__nativeBridgeV1) return;

  let activeRunId = null;
  const API = "/api";
  const nativeBridge = window.HydroAndroid || null;
  const ERROR_MARKER = "\u001eHYDRO_ERROR\u001e";

  async function request(path, options = {}) {
    const response = await fetch(API + path, {
      cache: "no-store",
      ...options,
      headers: {
        "Content-Type": "application/json",
        ...(options.headers || {})
      }
    });
    let data;
    try { data = await response.json(); }
    catch (_) { throw new Error("Invalid Hydro Studio server response"); }
    if (!response.ok)
      throw new Error(data.error || `HTTP ${response.status}`);
    return data;
  }

  async function run(source) {
    const code = String(source ?? "");

    if (nativeBridge && typeof nativeBridge.run === "function") {
      const output = String(nativeBridge.run(code) ?? "");
      if (output.startsWith(ERROR_MARKER))
        throw new Error(output.slice(ERROR_MARKER.length) || "Hydro Runtime error");
      return output || "Execution completed successfully.";
    }

    if (activeRunId) throw new Error("Hydro is already running");
    const started = await request("/run/start", {
      method: "POST",
      body: JSON.stringify({ code })
    });
    activeRunId = started.run_id;

    try {
      for (;;) {
        const result = await request(
          "/run/status?id=" + encodeURIComponent(activeRunId)
        );
        if (result.done) {
          const output = [result.stdout, result.stderr]
            .filter(Boolean).join("\n").trimEnd();
          if (!result.ok)
            throw new Error(output || `Hydro exit code ${result.exit_code}`);
          return output || "Execution completed successfully.";
        }
        await new Promise(resolve => setTimeout(resolve, 120));
      }
    } finally {
      activeRunId = null;
    }
  }

  async function stop() {
    if (nativeBridge) return false;
    if (!activeRunId) return false;
    try {
      await request("/run/stop", {
        method: "POST",
        body: JSON.stringify({ run_id: activeRunId })
      });
      return true;
    } catch (_) { return false; }
  }

  async function health() {
    if (nativeBridge && typeof nativeBridge.health === "function") {
      try { return JSON.parse(nativeBridge.health()); }
      catch (_) { return {ok:false, runtime:"Native Runtime health error"}; }
    }
    return request("/health");
  }

  window.HydroRuntime = { __nativeBridgeV1:true, run, stop, health };

  window.addEventListener("DOMContentLoaded", () => {
    health().then(info => {
      document.documentElement.dataset.hydroRuntime =
        info && info.ok ? "connected" : "disconnected";
      console.info("[Hydro Runtime]", info?.runtime || "unknown");
    }).catch(error => {
      document.documentElement.dataset.hydroRuntime = "disconnected";
      console.error("[Hydro Runtime]", error.message);
    });
  }, { once:true });
})();
