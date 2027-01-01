# SPDX-License-Identifier: GPL-3.0-or-later
"""Runs a server of made-up files, which now and then lets a connection fall, and reads them as a game would."""
import http.server
import random
import re
import subprocess
import sys
import tempfile
import threading
import urllib.parse
from pathlib import Path


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True
    chance = random.Random(3)

    def do_GET(self):
        data = (self.server.folder / urllib.parse.unquote(self.path).lstrip("/")).read_bytes()
        start, end = map(int, re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers["Range"]).groups())
        piece = data[start:end + 1]
        self.send_response(206)
        self.send_header("content-range", f"bytes {start}-{end}/{len(data)}")
        self.send_header("Content-Length", str(len(piece)))
        self.end_headers()
        luck = self.chance.random()
        if luck < 0.02:
            self.wfile.write(piece[:len(piece) // 2])
        else:
            self.wfile.write(piece)
        self.close_connection = luck < 0.05

    def log_message(self, *_):
        pass


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    made = random.Random(1)
    for name, size in {"Games/Big Game/default.xex": 200000, "Games/Big Game/data/Level 1 (é).bin": 3000001, "Games/Big Game/data/b.bin": 65536,
                       "Games/Big Game/data/a_b.bin": 65537, "Games/Big Game/data/ab.bin": 1, "Games/Big Game/data/empty": 0}.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(made.randbytes(size))
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    server.folder = root
    threading.Thread(target=server.serve_forever, daemon=True).start()
    done = subprocess.run([sys.argv[1], folder, f"http://127.0.0.1:{server.server_port}"], timeout=120)
    sys.exit(done.returncode)
