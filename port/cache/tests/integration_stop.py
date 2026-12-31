#!/usr/bin/env python3

from pathlib import Path
import subprocess
import sys
import tempfile
import time

FAKE_DAEMON = r"""
import json
import os
from pathlib import Path
import socket
import sys
import time

socket_path, ready_path, marker_path = sys.argv[1:]
with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
    server.bind(socket_path)
    server.listen()
    Path(ready_path).write_text("ready")
    while True:
        connection, _ = server.accept()
        with connection:
            data = b""
            while not data.endswith(b"\n"):
                chunk = connection.recv(4096)
                if not chunk:
                    break
                data += chunk
            if not data:
                continue
            request = json.loads(data)
            if request.get("op") != "stop":
                continue
            response = {"ok": True, "op": "stop", "pid": os.getpid()}
            connection.sendall(json.dumps(response).encode() + b"\n")
        time.sleep(0.5)
        Path(marker_path).write_text("stopped")
        break
try:
    os.unlink(socket_path)
except FileNotFoundError:
    pass
"""


def main():
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} /path/to/tgitcache", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="tgitcache-stop-test-") as temporary:
        base = Path(temporary)
        socket_path = base / "daemon.sock"
        ready_path = base / "ready"
        marker_path = base / "stopped"
        daemon = subprocess.Popen(
            [sys.executable, "-c", FAKE_DAEMON, str(socket_path), str(ready_path), str(marker_path)]
        )
        try:
            deadline = time.monotonic() + 5
            while not ready_path.exists():
                if daemon.poll() is not None:
                    print("fake daemon exited before becoming ready", file=sys.stderr)
                    return 1
                if time.monotonic() >= deadline:
                    print("fake daemon did not become ready", file=sys.stderr)
                    return 1
                time.sleep(0.01)

            completed = subprocess.run(
                [sys.argv[1], "--socket", str(socket_path), "stop"],
                capture_output=True,
                text=True,
                timeout=10,
            )
            exited_before_return = marker_path.exists()
            daemon.wait(timeout=3)

            if completed.returncode != 0:
                print(completed.stdout, end="", file=sys.stderr)
                print(completed.stderr, end="", file=sys.stderr)
                print(f"stop exited with {completed.returncode}", file=sys.stderr)
                return 1
            if not exited_before_return:
                print("stop returned before the daemon finished exiting", file=sys.stderr)
                return 1
        finally:
            if daemon.poll() is None:
                daemon.kill()
                daemon.wait()

    print("stop waits for daemon shutdown")
    return 0


if __name__ == "__main__":
    sys.exit(main())
