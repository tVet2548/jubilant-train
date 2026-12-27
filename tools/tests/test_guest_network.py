import tempfile
import unittest
from pathlib import Path

from check_guest_network import END, START, guest_default, main


def report(body):
    return f"{START}\n{body}\n{END}\n"


class GuestNetworkTest(unittest.TestCase):
    def test_ignores_wifi_when_ethernet_is_default(self):
        body = """Active default network: 42
    NetworkAgentInfo{ ni{[type: WIFI[]]} network{41} nc{[ Transports: WIFI Capabilities: INTERNET&VALIDATED]}}
    NetworkAgentInfo{ ni{[type: ETHERNET[]]} network{42} nc{[ Transports: ETHERNET Capabilities: INTERNET&VALIDATED]}}"""
        self.assertEqual(guest_default(report(body)), ("42", {"ETHERNET"}, {"INTERNET", "VALIDATED"}))

    def test_only_validated_default_wifi_passes(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "guest.log"
            content = """Active default network: 77
    NetworkAgentInfo{ network{77} nc{[ Transports: WIFI Capabilities: INTERNET&VALIDATED]}}"""
            path.write_text(report(content))
            self.assertEqual(main("wifi", path), 0)
            path.write_text(report(content.replace("&VALIDATED", "")))
            self.assertEqual(main("wifi", path), 1)
            path.write_text(report("Active default network: none"))
            self.assertEqual(main("offline", path), 0)
            path.write_text(f"{START}\nActive default network: none")
            self.assertEqual(main("offline", path), 1)


if __name__ == "__main__":
    unittest.main()
