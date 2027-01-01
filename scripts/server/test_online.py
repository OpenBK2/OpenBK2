"""Run against local Server and TestClient builds with disposable accounts and keys."""

import argparse
import base64
import hashlib
from contextlib import closing, redirect_stdout
import io
import os
from pathlib import Path
import secrets
import socket
import sqlite3
import subprocess
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from argon2 import PasswordHasher
from argon2.low_level import Type, hash_secret_raw
import online


def free_port(kind):
    with socket.socket(type=kind) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class LobbyTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.bin = self.root / "bin"
        self.bin.mkdir()
        self.database = self.root / "nivalnet-secure.db"
        self.secret = secrets.token_hex(16)
        self.operator = secrets.token_hex(16)
        self.room = secrets.token_hex(12)
        self.key = secrets.token_hex(12)
        self.admin = SimpleNamespace(
            directory=self.root, openssl=options.openssl, username="operator", bind="127.0.0.1",
            host="127.0.0.1", port=free_port(socket.SOCK_STREAM), pin=self.root / "server.pem",
        )
        self.other = self.root / "other"
        self.other.mkdir()
        with redirect_stdout(io.StringIO()):
            online.identity(self.admin)
            online.identity(SimpleNamespace(directory=self.other, openssl=options.openssl))
        self.configure()

    def configure(self):
        port = free_port(socket.SOCK_DGRAM)
        example = Path(__file__).resolve().parents[2] / "OBK2_Examples/ExampleServerConfig/server.xml"
        config = example.read_text(encoding="utf-8").replace("4200", str(port)).replace("4210", str(self.admin.port))
        (self.root / "server.xml").write_text(config, encoding="utf-8")
        (self.root / "client.xml").write_text(
            f"<Base><ServerNetVersion>3</ServerNetVersion><ServerPort>{port}</ServerPort>"
            "<ServerIP>127.0.0.1</ServerIP><GameHeartBeatPeriod>10000</GameHeartBeatPeriod>"
            "</Base>", encoding="ascii",
        )

    @staticmethod
    def stop(process):
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
        process.stdin.close()

    def launch(self, name, *args, pin=None):
        program = options.server if name.startswith("server") else options.client
        env = dict(os.environ, BK2_SERVER_PIN=str(pin or self.admin.pin))
        with (self.root / (name + ".log")).open("wb") as log:
            process = subprocess.Popen([program, *args], cwd=self.bin, env=env, stdin=subprocess.PIPE,
                                       stdout=log, stderr=subprocess.STDOUT)
        self.addCleanup(self.stop, process)
        return process

    @staticmethod
    def send(process, command):
        process.stdin.write((command + "\n").encode())
        process.stdin.flush()

    def wait_for(self, name, message):
        log = self.root / (name + ".log")
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            if message.encode() in log.read_bytes():
                return
            time.sleep(0.05)
        self.fail(f"{name} did not report {message!r}")

    def check_console(self, password, command="quit"):
        output = io.StringIO()

        def commands():
            yield command + "\n"
            for _ in range(50):
                if "has_password" in output.getvalue():
                    break
                time.sleep(0.1)
            yield "quit\n"

        with patch("getpass.getpass", return_value=password), patch("sys.stdin", commands()), redirect_stdout(output):
            online.console(self.admin)
        return output.getvalue()

    def test_lobby(self):
        with patch("getpass.getpass", return_value=self.operator):
            online.admin(self.admin)
        server = self.launch("server")
        self.wait_for("server", "TLS admin console enabled")
        with self.assertRaises(SystemExit):
            self.check_console(secrets.token_hex(16))
        self.wait_for("server", "Admin authentication failed")
        with patch.object(self.admin, "pin", self.other / "server.pem"), self.assertRaises(SystemExit):
            self.check_console(self.operator)

        wrong = self.launch("wrong-pin", pin=self.other / "server.pem")
        self.send(wrong, f"register WrongPin {self.secret} other other@example.com")
        first = self.launch("first")
        self.send(first, f"register TestA {self.secret} {self.key} a'b@example.com")
        self.wait_for("first", "my id is")
        second = self.launch("second")
        self.send(second, f"register TestB {self.secret} keyB b@example.com")
        self.wait_for("second", "my id is")
        for player in (first, second):
            self.send(player, "enter_lobby custom")
        time.sleep(0.3)
        self.send(first, "create_game")
        self.wait_for("first", "connected to game 1")
        self.send(first, f"send_game_info Room 4 {self.room} 1")
        time.sleep(0.5)
        self.send(second, f"connect_game 1 {self.room}")
        self.wait_for("first", "added to game")
        self.wait_for("second", "added to game")
        # Only the owner may change the room, even after another player has joined.
        self.send(second, "send_game_info Renamed 4 unused 1")
        time.sleep(0.5)
        listing = self.check_console(self.operator, "games custom")
        self.assertIn("has_password-1", listing)
        self.assertIn('"Room"', listing)
        self.assertNotIn("Renamed", listing)
        self.assertTrue(self.room not in listing)
        self.wait_for("wrong-pin", "Connection failed")
        with closing(sqlite3.connect(self.database)) as db:
            realm, = db.execute("SELECT salt FROM login_realm WHERE id=1").fetchone()
            rows = db.execute("SELECT nick,verifier,email FROM accounts ORDER BY nick").fetchall()
        self.assertEqual([row[0] for row in rows], ["TestA", "TestB"])
        self.assertEqual(rows[0][2], "a'b@example.com")
        self.assertTrue(rows[0][1] != rows[1][1])
        client_secrets = []
        for nick, verifier, _ in rows:
            salt = hashlib.sha256(b"OpenBK2 game login v1\n" + realm.encode() + nick.encode()).digest()[:16]
            raw = hash_secret_raw(self.secret.encode(), salt, 3, 65536, 1, 32, Type.ID)
            derived = base64.b64encode(raw).rstrip(b"=")
            client_secrets.append(derived)
            self.assertTrue(verifier.startswith("$argon2id$"))
            self.assertTrue(PasswordHasher().verify(verifier, derived))
        for process in (wrong, first, second, server):
            self.stop(process)

        # A certificate rotation must leave client-side password salts intact.
        for filename in ("server.pem", "server.key"):
            (self.root / filename).write_bytes((self.other / filename).read_bytes())
        # Verify the same file on restart, without the optional admin listener.
        self.admin.port = 0
        self.configure()
        self.launch("server2")
        self.wait_for("server2", "Admin console disabled")
        self.send(self.launch("invalid"), f"login TestA {secrets.token_hex(16)}")
        self.wait_for("invalid", "wrong password")
        self.send(self.launch("duplicate"), f"register TestA {self.secret} keyC c@example.com")
        self.wait_for("duplicate", "wrong password")
        self.send(self.launch("login"), f"login TestA {self.secret}")
        self.wait_for("login", "my id is")
        for path in [*self.root.rglob("*.log"), self.database, self.root / "admin.ini"]:
            data = path.read_bytes()
            for derived in client_secrets:
                self.assertFalse(derived in data, f"Client credential in {path.name}")
            for value in (self.secret, self.operator, self.room):
                self.assertFalse(value.encode() in data, f"Secret in {path.name}")
            if path.suffix == ".log":
                self.assertFalse(self.key.encode() in data, f"CD key in {path.name}")

    def test_no_admin_file_or_missing_pin(self):
        self.launch("server")
        self.wait_for("server", "Admin console disabled")
        with socket.socket() as sock:
            sock.settimeout(1)
            self.assertNotEqual(sock.connect_ex(("127.0.0.1", self.admin.port)), 0)
        client = self.launch("missing", pin=self.root / "missing.pem")
        self.send(client, f"register NoPin {self.secret} noPin no@example.com")
        self.wait_for("missing", "Connection failed")
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(db.execute("SELECT COUNT(*) FROM accounts").fetchone()[0], 0)

    def test_legacy_file_unchanged(self):
        with closing(sqlite3.connect(self.database)) as db:
            db.execute("CREATE TABLE users(nick TEXT, password TEXT)")
            db.commit()
        original = self.database.read_bytes()
        server = self.launch("server")
        self.assertNotEqual(server.wait(timeout=10), 0)
        self.wait_for("server", "fresh secure database")
        self.assertTrue(original == self.database.read_bytes())


if __name__ == "__main__":
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl")
    parser.add_argument("--server", required=True, type=lambda s: Path(s).resolve())
    parser.add_argument("--client", required=True, type=lambda s: Path(s).resolve())
    options = parser.parse_args()
    unittest.main(argv=[__file__], verbosity=2)
