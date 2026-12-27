"""Check the framework's selected network from the guest's own ConnectivityService."""
import re
import sys
from pathlib import Path

START = "[GUEST] Connectivity report start"
END = "[GUEST] Connectivity report end"


def guest_default(log):
    """Return (network ID, transports, capabilities), or None if the dump is missing."""
    _, separator, tail = log.rpartition(START)
    if not separator or END not in tail:
        return None
    report = tail.partition(END)[0]
    match = re.search(r"(?m)^\s*Active default network: (none|\d+)\s*$", report)
    if not match:
        return None
    net_id = match[1]
    if net_id == "none":
        return net_id, set(), set()
    for line in report.splitlines():
        if not re.search(r"^\s*NetworkAgentInfo[\[{]", line):
            continue
        agent_id = re.search(r"\bnetwork\{(\d+)\}|\bnetwork\{?\s*(\d+)\b", line)
        if not agent_id or net_id not in agent_id.groups():
            continue
        transports = re.search(r"\bTransports:\s*([A-Z0-9_&|]+)", line)
        capabilities = re.search(r"\bCapabilities:\s*([A-Z0-9_&|]+)", line)
        if transports and capabilities:
            return net_id, set(re.split("[&|]", transports[1])), set(re.split("[&|]", capabilities[1]))
    return None


def main(mode, path):
    network = guest_default(path.read_text()) if path.is_file() else None
    if network is None:
        print("Guest default network could not be determined from ConnectivityService.")
        return int(mode != "report")
    net_id, transports, capabilities = network
    print(f"Guest default network: {net_id}; transports: {', '.join(sorted(transports)) or 'none'}; "
          f"capabilities: {', '.join(sorted(capabilities)) or 'none'}")
    if mode == "offline" and net_id != "none":
        print("Expected no guest default network.")
        return 1
    if mode == "wifi" and not ("WIFI" in transports and {"INTERNET", "VALIDATED"} <= capabilities):
        print("Expected the default network to be validated Wi-Fi with internet.")
        return 1
    return 0


if __name__ == "__main__":
    mode, log_path = sys.argv[1:]
    if mode not in {"report", "wifi", "offline"}:
        raise SystemExit(f"Unknown network expectation: {mode}")
    raise SystemExit(main(mode, Path(log_path)))
