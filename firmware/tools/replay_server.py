"""Loopback dashboard rehearsal backed by the actual C capture/session logic."""
import argparse
import ctypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import secrets
from threading import Lock
import time
from urllib.parse import parse_qs, urlsplit


ROOT = Path(__file__).resolve().parents[1]
SAMPLE_COUNT = 1000
SAMPLE_PERIOD_US = 10_000


class Sample(ctypes.Structure):
    _fields_ = [("red", ctypes.c_uint32), ("ir", ctypes.c_uint32)]


class Replay:
    def __init__(self, library, clock=time.monotonic):
        self.lib = ctypes.CDLL(str(library))
        self.lib.replay_init.argtypes = [ctypes.c_uint32]
        self.lib.replay_init.restype = None
        self.lib.replay_start.restype = ctypes.c_uint32
        self.lib.replay_cancel.argtypes = [ctypes.c_uint32]
        self.lib.replay_cancel.restype = ctypes.c_bool
        self.lib.replay_progress.argtypes = [ctypes.c_size_t]
        self.lib.replay_progress.restype = None
        self.lib.replay_json.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.lib.replay_json.restype = ctypes.c_bool
        self.lib.ppg_replay_sample.argtypes = [ctypes.c_size_t]
        self.lib.ppg_replay_sample.restype = Sample
        self.lib.replay_init(secrets.randbits(32))
        self.clock = clock
        self.started = None

    def start(self):
        if session_id := self.lib.replay_start():
            self.started = self.clock()
        return session_id

    def state(self):
        if self.started is not None:
            elapsed = self.clock() - self.started
            self.lib.replay_progress(max(0, min(SAMPLE_COUNT, int(elapsed * 100))))
        buffer = ctypes.create_string_buffer(2304)
        if not self.lib.replay_json(buffer, len(buffer)):
            raise RuntimeError("Unable to encode the replay session")
        return json.loads(buffer.value)

    def record(self, session_id):
        state = self.state()
        if state["session_id"] != session_id or state["phase"] != "accepted":
            return None
        samples = [self.lib.ppg_replay_sample(i) for i in range(SAMPLE_COUNT)]
        return {
            "schema_version": 1, "session_id": session_id, "source": "replay",
            "sample_count": SAMPLE_COUNT, "sample_period_us": SAMPLE_PERIOD_US,
            "first_sample_device_us": 0, "observed_span_us": (SAMPLE_COUNT - 1) * SAMPLE_PERIOD_US,
            "samples": [[sample.red, sample.ir] for sample in samples],
        }


def dashboard_server(replay, key, port):
    guard = Lock()

    class Handler(BaseHTTPRequestHandler):
        def respond(self, code, data=None):
            if isinstance(data, bytes):
                body = data
                content_type = "text/html; charset=utf-8"
            else:
                body = b"" if data is None else json.dumps(data).encode()
                content_type = "application/json"
            self.send_response(code)
            self.send_header("Content-Type", content_type)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            if body:
                self.wfile.write(body)

        def route(self, method):
            url = urlsplit(self.path)
            if url.path == "/" and method == "GET":
                return 200, (ROOT / "src/web/index.html").read_bytes()
            if not secrets.compare_digest(self.headers.get("X-PPG-Key", "").encode(), key.encode()):
                return 401, {"error": "access_key"}
            if url.path == "/api/state" and method == "GET":
                return 200, replay.state()
            if url.path == "/api/start" and method == "POST":
                replay.state()
                if session_id := replay.start():
                    return 202, {"session_id": session_id}
                return 409, {"error": "busy"}
            if (url.path, method) in {("/api/cancel", "POST"), ("/api/record", "GET")}:
                raw = parse_qs(url.query).get("id", [""])[0]
                session_id = int(raw) if raw.isascii() and raw.isdigit() and len(raw) <= 10 else 0
                if not 0 < session_id <= 0xFFFFFFFF:
                    return 400, {"error": "session_id"}
                if method == "POST":
                    replay.state()
                    return (204, None) if replay.lib.replay_cancel(session_id) else (409, {"error": "inactive"})
                if data := replay.record(session_id):
                    return 200, data
                return 404, {"error": "record_unavailable"}
            return 404, {"error": "route"}

        def handle_route(self, method):
            with guard:
                result = self.route(method)
            self.respond(*result)

        def do_GET(self):
            self.handle_route("GET")

        def do_POST(self):
            self.handle_route("POST")

    return ThreadingHTTPServer(("127.0.0.1", port), Handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8042)
    args = parser.parse_args()
    key = secrets.token_hex(8)
    replay = Replay(ROOT / ".host-build/replay.so")
    with dashboard_server(replay, key, args.port) as server:
        print(f"Replay dashboard: http://127.0.0.1:{server.server_port} | Dashboard key: {key}", flush=True)
        server.serve_forever()


if __name__ == "__main__":
    main()
