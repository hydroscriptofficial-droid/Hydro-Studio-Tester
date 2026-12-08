#!/usr/bin/env python3
from __future__ import annotations
import json, os, shutil, signal, subprocess, tempfile
import threading, time, uuid
from pathlib import Path
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

ROOT = Path(__file__).resolve().parents[1]
UI = ROOT / "studio" / "ui"
SCRIPTS = ROOT / "scripts"
PORT = int(os.environ.get("HYDRO_STUDIO_PORT", "8765"))
TIMEOUT = 10
MAX_SOURCE = 1024 * 1024
MAX_OUTPUT = 2 * 1024 * 1024

RUNTIME = os.environ.get("HYDRO_BIN") or shutil.which("hydro")
if not RUNTIME or not Path(RUNTIME).is_file():
    raise SystemExit("Hydro Runtime executable not found")

RUNTIME = str(Path(RUNTIME).resolve())
v = subprocess.run([RUNTIME, "--version"], capture_output=True,
                   text=True, timeout=3)
VERSION = (v.stdout or v.stderr).strip()
if v.returncode or "Hydro Runtime v0.7.1" not in VERSION:
    raise SystemExit("Wrong Runtime version: " + VERSION)

SCRIPTS.mkdir(parents=True, exist_ok=True)
TASKS = {}
LOCK = threading.Lock()

def trim(s):
    s = s or ""
    return s if len(s) <= MAX_OUTPUT else s[:MAX_OUTPUT] + "\n[Output truncated]"

def collect(run_id, proc, temp, started):
    timed_out = False
    try:
        try:
            out, err = proc.communicate(timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            timed_out = True
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            out, err = proc.communicate()
            err = (err or "") + f"\nHydro Studio: timeout after {TIMEOUT}s"

        with LOCK:
            task = TASKS.get(run_id)
            if task:
                stopped = bool(task.get("stop_requested"))
                task.update({
                    "done": True,
                    "stdout": trim(out),
                    "stderr": trim(err),
                    "exit_code": 124 if timed_out else (
                        130 if stopped else int(proc.returncode or 0)),
                    "duration_ms": round((time.monotonic()-started)*1000),
                    "timed_out": timed_out,
                    "stopped": stopped,
                    "finished_at": time.monotonic()
                })
    except Exception as exc:
        with LOCK:
            if run_id in TASKS:
                TASKS[run_id].update({
                    "done": True, "stdout": "",
                    "stderr": "Runner error: " + str(exc),
                    "exit_code": 1,
                    "duration_ms": round((time.monotonic()-started)*1000),
                    "finished_at": time.monotonic()
                })
    finally:
        temp.unlink(missing_ok=True)

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=str(UI), **kw)

    server_version = "HydroStudio/1.0"

    def log_message(self, fmt, *args):
        print("[Hydro Studio] " + fmt % args)

    def host_ok(self):
        host = (self.headers.get("Host") or "").split(":")[0].lower()
        return host in ("127.0.0.1", "localhost")

    def reply(self, status, data):
        body = json.dumps(data, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        try:
            size = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            raise ValueError("Invalid Content-Length")
        if size < 0 or size > MAX_SOURCE + 8192:
            raise ValueError("Request too large")
        try:
            data = json.loads(self.rfile.read(size).decode("utf-8"))
        except Exception as exc:
            raise ValueError("Invalid JSON: " + str(exc))
        if not isinstance(data, dict):
            raise ValueError("JSON object required")
        return data

    def do_GET(self):
        if not self.host_ok():
            return self.reply(403, {"ok": False, "error": "Localhost only"})
        url = urlparse(self.path)

        if url.path == "/api/health":
            return self.reply(200, {
                "ok": True, "runtime": VERSION, "api": "1.0.0"
            })

        if url.path == "/api/run/status":
            rid = parse_qs(url.query).get("id", [""])[0]
            with LOCK:
                task = TASKS.get(rid)
                if not task:
                    return self.reply(404, {
                        "ok": False, "error": "Run not found"
                    })
                if not task.get("done"):
                    return self.reply(200, {"ok": True, "done": False})
                result = {k: task.get(k) for k in (
                    "stdout", "stderr", "exit_code", "duration_ms",
                    "timed_out", "stopped"
                )}
                result.update({
                    "ok": task["exit_code"] == 0, "done": True
                })
                return self.reply(200, result)

        return super().do_GET()

    def do_POST(self):
        if not self.host_ok():
            return self.reply(403, {"ok": False, "error": "Localhost only"})
        url = urlparse(self.path)

        if url.path == "/api/run/start":
            temp = None
            rid = uuid.uuid4().hex
            try:
                data = self.body()
                source = data.get("code")
                if not isinstance(source, str):
                    return self.reply(400, {
                        "ok": False, "error": "code must be a string"
                    })
                if len(source.encode("utf-8")) > MAX_SOURCE:
                    return self.reply(413, {
                        "ok": False, "error": "Source exceeds 1 MB"
                    })

                with LOCK:
                    if any(not t.get("done") for t in TASKS.values()):
                        return self.reply(409, {
                            "ok": False,
                            "error": "Another Hydro program is running"
                        })
                    for key in list(TASKS):
                        t = TASKS[key]
                        if t.get("done") and time.monotonic()-t.get(
                            "finished_at", 0) > 60:
                            TASKS.pop(key, None)
                    TASKS[rid] = {"done": False, "starting": True}

                fd, name = tempfile.mkstemp(
                    prefix=".studio-run-", suffix=".hydro", dir=SCRIPTS
                )
                temp = Path(name)
                with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as f:
                    f.write(source)

                started = time.monotonic()
                proc = subprocess.Popen(
                    [RUNTIME, str(temp)], cwd=str(SCRIPTS),
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                    text=True, encoding="utf-8", errors="replace",
                    start_new_session=True
                )
                with LOCK:
                    TASKS[rid].update({"proc": proc, "starting": False})
                threading.Thread(
                    target=collect, args=(rid, proc, temp, started),
                    daemon=True
                ).start()
                return self.reply(202, {"ok": True, "run_id": rid})
            except Exception as exc:
                if temp:
                    temp.unlink(missing_ok=True)
                with LOCK:
                    TASKS.pop(rid, None)
                return self.reply(500, {"ok": False, "error": str(exc)})

        if url.path == "/api/run/stop":
            try:
                rid = self.body().get("run_id")
                with LOCK:
                    task = TASKS.get(rid)
                    if not task or task.get("done"):
                        return self.reply(200, {
                            "ok": True, "stopped": False
                        })
                    proc = task.get("proc")
                    if not proc or proc.poll() is not None:
                        return self.reply(200, {
                            "ok": True, "stopped": False
                        })
                    task["stop_requested"] = True
                try:
                    os.killpg(proc.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
                return self.reply(200, {"ok": True, "stopped": True})
            except Exception as exc:
                return self.reply(400, {"ok": False, "error": str(exc)})

        return self.reply(404, {"ok": False, "error": "Unknown endpoint"})

def main():
    if not (UI / "index.html").is_file():
        raise SystemExit("Studio index.html not found")
    server = ThreadingHTTPServer(("127.0.0.1", PORT), Handler)
    print(f"Hydro Studio Runtime Bridge: http://127.0.0.1:{PORT}")
    print("Runtime:", VERSION)
    print("Local-only. Press Ctrl+C to stop.")
    try:
        server.serve_forever(poll_interval=0.25)
    except KeyboardInterrupt:
        print("\nHydro Studio stopped.")
    finally:
        server.server_close()

if __name__ == "__main__":
    main()
