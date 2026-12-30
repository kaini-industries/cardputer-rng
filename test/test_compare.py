"""Check the extended verifier without building the C++ fixtures."""

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


class ComparisonTests(unittest.TestCase):
    def test_optimized_python_rejects_empty_output(self):
        script = Path(__file__).resolve().parent / "extended" / "compare.py"
        with TemporaryDirectory() as work:
            # A successful process with no data must still fail verification.
            fixture = Path(work) / "fixtures"
            fixture.write_text("#!/bin/sh\nexit 0\n")
            fixture.chmod(0o700)
            result = subprocess.run(
                [sys.executable, "-I", "-O", script], cwd=work,
                capture_output=True, text=True, timeout=10,
            )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("session 0", result.stderr)
        self.assertNotIn("Verified", result.stdout)
