"""Serve the N6 test sequence or a time-limited read-only live query."""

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
        if self.path != query_path:
            self.send_error(404)
            return

        self.server.step += 1
        step = self.server.step
        if not args.live_seconds and step == 2:
            data = b'{"status":"success","data":{"resultType":"vector","result":[]}}'
        elif not args.live_seconds and step == 3:
            data = b'{"status":"success","data":{'
        elif not args.live_seconds and step == 4:
            self.log_message("delaying response for timeout test")
            time.sleep(7)
            return
        else:
            # The remote command only uses the locally generated request.
            url = "http://127.0.0.1:9090" + query_path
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
    parser.add_argument("--live-seconds", type=int, default=0,
                        help="Forward only real queries for up to 600 seconds")
    parser.add_argument("--path", type=Path, default=Path("build/gateway/nodes.path"))
    args = parser.parse_args()
    if not 0 <= args.live_seconds <= 600:
        parser.error("Live duration must be between 0 and 600 seconds")
    query_path = args.path.read_text().strip()
    if args.listen.is_unspecified or not re.fullmatch(r"/api/v1/query\?query=[A-Za-z0-9%_.~-]+", query_path):
        parser.error("Specify a single local address and a generated nodes query path")

    with Relay((str(args.listen), args.port), Handler) as server:
        server.failed = False
        deadline = time.monotonic() + (args.live_seconds or 180)
        server.timeout = 1
        while (args.live_seconds or server.step < 5) and time.monotonic() < deadline and not server.failed:
            server.handle_request()
        if server.failed or (not args.live_seconds and server.step != 5):
            raise SystemExit("Relay test incomplete")
