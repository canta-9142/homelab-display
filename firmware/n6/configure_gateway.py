"""Generate the N6 request and its exact path for the development relay."""

from ipaddress import IPv4Address
from pathlib import Path
import re
import sys
from urllib.parse import quote

address, port, job, instance = sys.argv[1:]
ip = IPv4Address(address)
port = int(port)
if not 1 <= port <= 65535:
    sys.exit("Expected a TCP port in 1..65535")
if not all(re.fullmatch(r"[A-Za-z0-9_.:-]{1,64}", s) for s in (job, instance)):
    sys.exit("Invalid job or instance label")

idle = f'node_cpu_seconds_total{{job="{job}",instance="{instance}",mode="idle"}}'
cpu = f"100*(1-avg by(instance)(rate({idle}[5m])))"
observed = f"min by(instance)(timestamp({idle}))"
query = (
    f'label_replace({cpu},"field","cpu","instance",".*") or '
    f'label_replace({observed},"field","observed","instance",".*")'
)
path = "/api/v1/query?query=" + quote(query, safe="")
Path("cpu.path").write_text(path + "\n")
Path("gateway_config.h").write_text(
    f"""#define SERVER_IPV4 {int(ip)}UL
#define SERVER_PORT {port}
#define SERVER_HOST "{ip}:{port}"
#define CPU_PATH "{path}"
#define CPU_INSTANCE "{instance}"
"""
)
