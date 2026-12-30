"""Generate a fixed display endpoint or the equivalent direct Prometheus query."""

from ipaddress import IPv4Address
from pathlib import Path
import re
import sys
from urllib.parse import quote

address, port, job, proxy, ntp = sys.argv[1:]
ip = IPv4Address(address)
port = int(port)
if not 1 <= port <= 65535:
    sys.exit("Expected a TCP port in 1..65535")
if not re.fullmatch(r"[A-Za-z0-9_.:-]{1,64}", job):
    sys.exit("Invalid job label")

selector = f'job="{job}",instance=~"ryzen|rock3b|cubiea5e"'
idle = f'node_cpu_seconds_total{{{selector},mode="idle"}}'
available = f"node_memory_MemAvailable_bytes{{{selector}}}"
total = f"node_memory_MemTotal_bytes{{{selector}}}"
fields = {
    "cpu": f"100*(1-avg by(instance)(rate({idle}[5m])))",
    "observed": f"min by(instance)(timestamp({idle}))",
    "memory": f"100*(1-{available}/{total})",
    "memory_observed": f"timestamp({available})",
}
query = " or ".join(f'label_replace({expr},"field","{key}","","")' for key, expr in fields.items())
path = "/api/v1/query?query=" + quote(query, safe="")
Path("nodes.path").write_text(path + "\n")
if proxy == "ON":
    path = "/display/v1/nodes"
if len(path) >= 1024:
    sys.exit("Query exceeds the NetX request path limit")
Path("gateway_config.h").write_text(
    f"""#define SERVER_IPV4 {int(ip)}UL
#define SERVER_PORT {port}
#define SERVER_HOST "{ip}:{port}"
#define NODES_PATH "{path}"
""" + ('#define CI_RUN_PATH "/display/v1/ci-run"\n#define CI_PATH "/display/v1/ci"\n' if proxy == "ON" else "")
    + (f"#define NTP_IPV4 {int(IPv4Address(ntp))}UL\n" if ntp else "")
)
