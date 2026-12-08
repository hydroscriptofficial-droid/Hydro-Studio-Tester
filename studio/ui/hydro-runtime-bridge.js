/* Hydro Studio -> native Hydro Runtime v0.7.1 */
(() => {
  "use strict";
  if (window.HydroRuntime?.__nativeBridgeV1) return;

  let activeRunId = null;
  const API = "/api";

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
    if (activeRunId) throw new Error("Hydro is already running");
    const started = await request("/run/start", {
      method: "POST",
      body: JSON.stringify({ code: String(source ?? "") })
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
          if (!result.ok) {
            throw new Error(output || `Hydro exit code ${result.exit_code}`);
          }
          return output || "Execution completed successfully.";
        }
        await new Promise(resolve => setTimeout(resolve, 120));
      }
    } finally {
      activeRunId = null;
    }
  }

  async function stop() {
    if (!activeRunId) return false;
    try {
      await request("/run/stop", {
        method: "POST",
        body: JSON.stringify({ run_id: activeRunId })
      });
      return true;
    } catch (_) { return false; }
  }

  window.HydroRuntime = {
    __nativeBridgeV1: true,
    run,
    stop,
    health: () => request("/health")
  };

  window.addEventListener("DOMContentLoaded", () => {
    window.HydroRuntime.health().then(info => {
      document.documentElement.dataset.hydroRuntime = "connected";
      console.info("[Hydro Runtime]", info.runtime);
    }).catch(error => {
      document.documentElement.dataset.hydroRuntime = "disconnected";
      console.error("[Hydro Runtime]", error.message);
    });
  }, { once: true });
})();
