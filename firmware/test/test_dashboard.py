import json
from pathlib import Path
import sys
from threading import Thread
from urllib.error import HTTPError
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from replay_server import Replay, dashboard_server


def main():
    now = [0.0]
    key = "0123456789abcdef"
    replay = Replay(ROOT / ".host-build/replay.so", clock=lambda: now[0])
    with dashboard_server(replay, key, 0) as server:
        worker = Thread(target=server.serve_forever, daemon=True)
        worker.start()

        def request(path, method="GET", auth=True):
            headers = {"X-PPG-Key": key} if auth else {}
            req = Request(f"http://127.0.0.1:{server.server_port}{path}", method=method, headers=headers)
            try:
                response = urlopen(req, timeout=3)
            except HTTPError as error:
                response = error
            with response:
                payload = response.read()
                if response.headers.get_content_type() == "application/json" and payload:
                    payload = json.loads(payload)
                return response.status, payload

        try:
            status, page = request("/", auth=False)
            assert status == 200 and b"<canvas" in page and b">Export JSON<" in page
            assert request("/api/state", auth=False)[0] == 401
            assert request("/api/state")[1]["phase"] == "idle"
            first = request("/api/start", "POST")
            assert first[0] == 202 and request("/api/start", "POST")[0] == 409
            now[0] = 2.0
            view = request("/api/state")[1]
            assert view["phase"] == "capturing" and view["sample_count"] == 200 and len(view["waveform"]) == 50
            first_id = first[1]["session_id"]
            assert request(f"/api/cancel?id={first_id}", "POST")[0] == 204
            assert request("/api/state")[1]["phase"] == "cancelled"
            assert request(f"/api/record?id={first_id}")[0] == 404
            second_id = request("/api/start", "POST")[1]["session_id"]
            now[0] = 13.0
            status, result = request("/api/state")
            assert status == 200 and result["phase"] == "accepted" and result["estimate"] is None
            status, record = request(f"/api/record?id={second_id}")
            assert status == 200 and record["source"] == "replay" and len(record["samples"]) == 1000
            assert request(f"/api/cancel?id={first_id}", "POST")[0] == 409
        finally:
            server.shutdown()
            worker.join()
    print("Dashboard HTTP replay, authentication, cancellation and export tests passed.")


if __name__ == "__main__":
    main()
