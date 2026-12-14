"""Run with python test_auth.py after building auth.exe. Uses temporary dummy data."""
import hashlib
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

EXE = Path(__file__).resolve().with_name("auth.exe")
FIRST = "sample password one"
NEXT = "changed password two"


class AccountTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.db = self.folder / "auth-v2.db"

    def command(self, *answers, success=True):
        result = subprocess.run(
            [str(EXE)], cwd=self.folder, input="\n".join(answers) + "\n",
            capture_output=True, text=True, timeout=30,
        )
        self.assertEqual(result.returncode, 0 if success else 1, result.stderr)
        return result.stdout + result.stderr

    def signup(self, name="alice"):
        output = self.command("2", name, name + "@example.org", FIRST, FIRST)
        return re.search(r"Recovery code: ([a-f0-9]{32})", output)[1]

    def test_sign_up_and_login(self):
        self.signup()
        self.assertIn("Login successful", self.command("1", "alice", FIRST))
        self.command("1", "alice", NEXT, success=False)
        self.command("1", "nobody", FIRST, success=False)

    def test_storage_and_salts(self):
        code = self.signup()
        self.signup("bob")
        data = self.db.read_text()
        self.assertNotIn(FIRST, data)
        self.assertNotIn(code, data)
        a, b = [row.split() for row in data.splitlines()]
        self.assertNotEqual(a[3], b[3])
        self.assertNotEqual(a[4], b[4])
        self.assertNotEqual(a[3], a[5])
        for secret, salt, digest in [(FIRST, a[3], a[4]), (code, a[5], a[6])]:
            expected = hashlib.pbkdf2_hmac("sha256", secret.encode(), salt.encode(), 600000)
            self.assertEqual(expected.hex(), digest)

    def test_reset_rotates_code_and_password(self):
        old = self.signup()
        self.signup("bob")
        output = self.command("3", "alice", old, NEXT, NEXT)
        new = re.search(r"Recovery code: ([a-f0-9]{32})", output)[1]
        self.assertNotEqual(old, new)
        self.command("3", "alice", old, FIRST, FIRST, success=False)
        self.command("1", "alice", FIRST, success=False)
        self.command("1", "alice", NEXT)
        self.command("1", "bob", FIRST)
        self.command("3", "alice", new, FIRST, FIRST)

    def test_rejected_changes_preserve_account(self):
        code = self.signup()
        before = self.db.read_bytes()
        self.command("2", "alice", "other@example.org", NEXT, NEXT, success=False)
        self.command("3", "alice", "alice@example.org", NEXT, NEXT, success=False)
        self.command("3", "alice", code, FIRST, NEXT, success=False)
        self.assertEqual(before, self.db.read_bytes())

    def test_invalid_input_and_cancellation(self):
        self.command("2", "bad name", success=False)
        self.command("2", "alice", "no-email", success=False)
        self.command("2", "alice", "a@example.org", "short", "short", success=False)
        self.command("2", "alice", "a@example.org", FIRST, success=False)
        self.assertFalse(self.db.exists())

    def test_invalid_database_is_not_overwritten(self):
        self.db.write_text("invalid record\n")
        self.command("2", "alice", "a@example.org", FIRST, FIRST, success=False)
        self.assertEqual(self.db.read_text(), "invalid record\n")

    def test_legacy_file_is_ignored(self):
        old = self.folder / "loginData.txt"
        old.write_text("alice*alice@example.org*" + FIRST + "\n")
        self.command("1", "alice", FIRST, success=False)
        self.signup()
        self.assertEqual(old.read_text(), "alice*alice@example.org*" + FIRST + "\n")


if __name__ == "__main__":
    unittest.main(verbosity=2)
