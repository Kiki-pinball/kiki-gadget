"""Exercise the actual helper process, loopback boundary and recording lifecycle."""
import ctypes
import http.client
import json
import os
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile
import time

kernel = ctypes.WinDLL("kernel32", use_last_error=True)
kernel.CreateEventW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_wchar_p]
kernel.CreateEventW.restype = ctypes.c_void_p
kernel.SetEvent.argtypes = [ctypes.c_void_p]
kernel.CloseHandle.argtypes = [ctypes.c_void_p]


def wait_until(predicate, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.1)
    raise AssertionError("Timed out waiting for metrics worker")


def main():
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="kiki-metrics-") as temporary:
        data = Path(temporary)
        token = secrets.token_hex(16)
        event = kernel.CreateEventW(None, True, False, "Local\\KikiMetrics-" + token)
        assert event
        worker = subprocess.Popen(
            [str(exe), "--metrics-worker", str(os.getpid()), token, str(data)],
            creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            rendezvous = data / "cache" / ("metrics-" + token + ".port")
            wait_until(rendezvous.exists)
            port = int(rendezvous.read_text())
            origin = f"http://127.0.0.1:{port}"

            def request(route="snapshot", method="GET", headers=None, prefix=None):
                connection = http.client.HTTPConnection("127.0.0.1", port, timeout=6)
                connection.request(method, "/" + (prefix or token) + "/" + route, headers=headers or {})
                response = connection.getresponse()
                body = response.read().decode("utf-8")
                status = response.status
                connection.close()
                return status, body

            status, body = request("")
            assert status == 200 and "Performance Monitor" in body
            assert request("performance.js")[0] == 200
            assert request("performance.css")[0] == 200
            assert request(prefix="not-authorized")[0] == 403
            assert request(headers={"Origin": "https://example.invalid"})[0] == 403
            assert request(headers={"Host": "example.invalid"})[0] == 403
            assert request("record/start", "POST")[0] == 403
            assert request("record/start")[0] == 404
            time.sleep(1.2)
            status, body = request()
            current = json.loads(body)["current"]
            assert status == 200 and current["totalRam"] > 0
            collector = next(p for p in current["processes"] if p["pid"] == worker.pid)
            assert collector["group"] == "monitor"
            assert request("snapshot?after=bad")[0] == 400
            headers = {"Origin": origin, "X-Kiki-Metrics": token}
            status, body = request("record/start", "POST", headers)
            assert status == 200 and json.loads(body)["recording"]
            log = Path(json.loads(body)["recordingPath"])
            assert log.parent == data / "logs" / "performance"
            assert request("mark", "POST", headers)[0] == 200
            # No viewer heartbeat. An explicit recording must survive the idle timeout.
            time.sleep(13)
            assert worker.poll() is None
            status, body = request("record/stop", "POST", headers)
            assert status == 200 and not json.loads(body)["recording"]
            lines = [json.loads(line) for line in log.read_text().splitlines()]
            assert any(line.get("type") == "marker" for line in lines)
            assert sum("timestamp" in line for line in lines) >= 8
            worker.wait(timeout=16)
            assert worker.returncode == 0
            assert not rendezvous.exists()
            print("Verified helper HTTP boundary, live sampling, recording after viewer close, and idle exit.")
        finally:
            kernel.SetEvent(event)
            try:
                worker.wait(timeout=8)
            except subprocess.TimeoutExpired:
                worker.kill()
                worker.wait()
            kernel.CloseHandle(event)


if __name__ == "__main__":
    main()
