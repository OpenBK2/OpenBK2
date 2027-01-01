"""Exercise the local image with a real TestClient and an isolated, disposable volume."""

import argparse
from contextlib import contextmanager
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
import time

from local import ROOT, install_pin


@contextmanager
def player(executable, root, name):
    # Exercise the game's default Data/server.pem lookup, without a pin override.
    env = dict(os.environ, OPENBK2_DATA_DIR=str(root))
    env.pop("BK2_SERVER_PIN", None)
    log = root / (name + ".log")
    with log.open("wb") as stream, subprocess.Popen(
        [executable], env=env, cwd=root / "bin", stdin=subprocess.PIPE, stdout=stream, stderr=subprocess.STDOUT
    ) as process:
        def command(line, expected=None):
            process.stdin.write((line + "\n").encode())
            process.stdin.flush()
            if expected:
                deadline = time.monotonic() + 25
                while time.monotonic() < deadline:
                    if expected.encode() in log.read_bytes():
                        return
                    if process.poll() is not None:
                        break
                    time.sleep(0.1)
                raise RuntimeError(f"{name} did not report {expected!r}")

        try:
            yield command
        finally:
            if process.poll() is None:
                process.terminate()


def exercise(client, root):
    with socket.socket(type=socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    project = "openbk2-test-" + secrets.token_hex(8)
    env = dict(os.environ, BK2_BIND_IP="127.0.0.1", BK2_PORT=str(port), BK2_IMAGE="openbk2-server:local")

    def compose(*args, capture=False):
        cmd = ["docker", "compose", "-f", "compose.yaml", "-p", project, *args]
        return subprocess.run(cmd, check=True, cwd=ROOT, env=env, stdout=subprocess.PIPE if capture else None).stdout

    data = root / "Data"
    data.mkdir()
    (root / "bin").mkdir()
    (root / "client.xml").write_text(
        f"<Base><ServerNetVersion>3</ServerNetVersion><ServerPort>{port}</ServerPort>"
        "<ServerIP>127.0.0.1</ServerIP><GameHeartBeatPeriod>10000</GameHeartBeatPeriod></Base>", encoding="ascii",
    )

    def start():
        compose("up", "--no-build", "--force-recreate", "-d", "--wait", "--wait-timeout", "45")
        # A changed certificate must fail on the second call.
        install_pin(data, compose("exec", "-T", "server", "cat", "/var/lib/openbk2/server.pem", capture=True))

    secret = secrets.token_hex(16)
    try:
        start()
        with player(client, root, "host") as host, player(client, root, "guest") as guest:
            host(f"register TestA {secret} keyA a@example.com", "my id is")
            guest(f"register TestB {secret} keyB b@example.com", "my id is")
            host("enter_lobby custom")
            guest("enter_lobby custom")
            time.sleep(0.3)
            host("create_game", "connected to game 1")
            host("send_game_info Room 4 testroom 1")
            time.sleep(0.5)
            guest("connect_game 1 testroom", "added to game")
        start()
        with player(client, root, "returning") as returning:
            returning(f"login TestA {secret}", "my id is")
        print("Registration, room join, pin persistence and login after recreation passed.")
    finally:
        # Only the randomly named project above owns the test accounts and keys.
        compose("down", "--volumes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        exercise(args.client.resolve(), Path(work))
