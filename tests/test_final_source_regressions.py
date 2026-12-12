#!/usr/bin/env python3
"""Regression guards for the final-source blockers found in review.

These are source-level checks (no device required). They exist to keep the
endpoint and raw-syscall invariants from drifting again during the rebrand.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "jni" / "src"

PANEL = SRC / "integrity.hpp"
SYSCALL = SRC / "other" / "SafeSyscall.h"
LOGIN = SRC / "Login" / "Jni_Stuff.h"

EXPECTED_ENDPOINT = "https://kebluuu.vipsite.in/darkx/connect.php"
EXPECTED_HOST = "kebluuu.vipsite.in"
OLD_HOST = "kebluuu.myvipsite.fun"
SERVER_PHP = Path.home() / ".antigem" / "uploads" / "13a007c60d974478" / "connect.php"


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def decoded_login_url() -> str:
    text = read(LOGIN)
    block = text.split("buildLoginUrl()", 1)[1].split("getSrvScrt()", 1)[0]
    array = re.search(r"static const unsigned char m\[\]\s*=\s*\{(.*?)\}", block, re.S)
    assert array is not None, "login URL byte array not found"
    byte_values = [int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]{2})", array.group(1))]
    key_match = re.search(r"m\[i\]\s*\^\s*(0x[0-9A-Fa-f]{2})", block)
    assert key_match is not None, "login URL xor key not found"
    key = int(key_match.group(1), 16)
    return "".join(chr(value ^ key) for value in byte_values)


class FinalSourceRegressionTests(unittest.TestCase):
    def test_panel_url_invariant_matches_actual_url(self):
        text = read(PANEL)
        literal = re.search(r"GetPanelURL\(\).*?oxorany\(\"([^\"]+)\"\)", text, re.S)
        self.assertIsNotNone(literal, "GetPanelURL literal not found")
        self.assertIn(EXPECTED_HOST, literal.group(1))
        tamper_block = text.split("BackgroundTamperMonitor()", 1)[1]
        self.assertIn(f'oxorany("{literal.group(1)}")', tamper_block)
        self.assertNotIn("length() != 37", tamper_block)

    def test_aarch64_syscall_keeps_x0_as_input_and_output(self):
        text = read(SYSCALL)
        block = text.split("#if defined(__aarch64__)", 1)[1].split("#else", 1)[0]
        self.assertIn('"+r"(x0)', block, "x0 must be read-write so a1 reaches svc")
        self.assertNotIn('"=r"(x0)', block, "write-only x0 can discard the a1 input")

    def test_login_url_decodes_to_canonical_endpoint(self):
        self.assertEqual(decoded_login_url(), EXPECTED_ENDPOINT)

    def test_login_url_no_longer_contains_old_domain(self):
        self.assertNotIn(OLD_HOST, decoded_login_url())

    def test_verify_host_accepts_generated_login_url(self):
        text = read(LOGIN)
        host = re.search(r"verifyHost\s*\([^)]*\).*?oxorany\(\"([^\"]+)\"\)", text, re.S)
        self.assertIsNotNone(host, "verifyHost expected-host literal not found")
        self.assertIn(host.group(1), decoded_login_url())

    def test_panel_and_login_host_are_identical(self):
        panel = re.search(r"GetPanelURL\(\).*?oxorany\(\"([^\"]+)\"\)", read(PANEL), re.S)
        self.assertIsNotNone(panel)
        self.assertIn(EXPECTED_HOST, panel.group(1))
        self.assertIn(EXPECTED_HOST, decoded_login_url())
        self.assertTrue(decoded_login_url().endswith("/darkx/connect.php"))

    def test_login_endpoint_matches_server_php_contract(self):
        declared = EXPECTED_ENDPOINT
        if SERVER_PHP.is_file():
            match = re.search(r"//\s*URL:\s*(\S+)", read(SERVER_PHP))
            if match:
                declared = match.group(1)
        self.assertEqual(decoded_login_url(), declared)


if __name__ == "__main__":
    unittest.main(verbosity=2)
