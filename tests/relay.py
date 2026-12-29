"""Replay the five N6 polling checks using two read-only queries over SSH."""

import argparse
from http.server import BaseHTTPRequestHandler, HTTPServer
from ipaddress import IPv4Address
from pathlib import Path
import re
import shlex
import subprocess
import time


class Relay(HTTPServer):
    step = 0

    def verify_request(self, request, address):
        request.settimeout(5)
        return address[0] == str(args.client)


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != cpu_path:
            self.send_error(404)
            return

        self.server.step += 1
        step = self.server.step
        if step == 2:
            data = b'{"status":"success","data":{"resultType":"vector","result":[]}}'
        elif step == 3:
            data = b'{"status":"success","data":{'
        elif step == 4:
            self.log_message("delaying response for timeout test")
            time.sleep(7)
            return
        else:
            # The remote command only uses the locally generated request.
            url = "http://127.0.0.1:9090" + cpu_path
            try:
                data = subprocess.check_output(
                    [
                        "ssh", "-o", "StrictHostKeyChecking=yes", "-o", "BatchMode=yes",
                        "-o", "ConnectTimeout=3", "--", args.ssh,
                        "curl -fsS --max-time 3 " + shlex.quote(url),
                    ],
                    timeout=7,
                )
            except subprocess.SubprocessError:
                self.send_error(502)
                self.server.failed = True
                return
        self.log_message("step %d: %r", step, data)
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_request(self, *args):
        pass


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--listen", required=True, type=IPv4Address)
    parser.add_argument("--port", required=True, type=int)
    parser.add_argument("--client", required=True, type=IPv4Address)
    parser.add_argument("--ssh", required=True)
    parser.add_argument("--path", type=Path, default=Path("build/gateway/cpu.path"))
    args = parser.parse_args()
    cpu_path = args.path.read_text().strip()
    if args.listen.is_unspecified or not re.fullmatch(r"/api/v1/query\?query=[A-Za-z0-9%_.~-]+", cpu_path):
        parser.error("Specify a single local address and a generated CPU query path")

    with Relay((str(args.listen), args.port), Handler) as server:
        server.failed = False
        deadline = time.monotonic() + 180
        server.timeout = 1
        while server.step < 5 and time.monotonic() < deadline and not server.failed:
            server.handle_request()
        if server.failed or server.step != 5:
            raise SystemExit("Relay test incomplete")
