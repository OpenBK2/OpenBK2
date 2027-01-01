"""Start the loopback lobby and provision the public pin for a local game."""

import argparse
import os
from pathlib import Path
import platform
import re
import ssl
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
DEBUG = ROOT / "out" / "build" / f"{platform.system()}-x64-Debug"
GAME = "Game.exe" if os.name == "nt" else "Game"
BUILT_GAME = DEBUG / "Versions/Temporary/Engine/Sources/Game" / GAME
COMPOSE = ["docker", "compose", "-f", "compose.yaml", "-p", "openbk2"]


def game_data():
    # OPENBK2_DATA_DIR is the installation root, one level above Data.
    if root := os.getenv("OPENBK2_DATA_DIR"):
        return Path(root) / "Data"
    cache = DEBUG / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(encoding="utf-8").splitlines():
            if line.startswith("CMAKE_INSTALL_PREFIX:"):
                data = Path(line.split("=", 1)[1]) / "Data"
                if data.is_dir():
                    return data
    return ROOT / "Versions/Current/Data"


def install_pin(data, pem):
    # Keep the host directory outside the container. Only accept one public certificate.
    pem = pem.replace(b"\r\n", b"\n").strip() + b"\n"
    if not re.fullmatch(rb"-----BEGIN CERTIFICATE-----\n[A-Za-z0-9+/=\n]+-----END CERTIFICATE-----\n", pem):
        raise SystemExit("Expected one public PEM certificate from the lobby.")
    ssl.PEM_cert_to_DER_cert(pem.decode("ascii"))
    pin = data / "server.pem"
    try:
        with pin.open("xb") as file:
            file.write(pem)
    except FileExistsError:
        if pin.read_bytes().strip().replace(b"\r\n", b"\n") != pem.strip():
            raise SystemExit(f"Different pin at {pin}. Back it up and move it aside before switching servers.")
    print(f"Local lobby certificate at {pin}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-dir", type=Path, help="the game's Data directory")
    parser.add_argument("--port", type=int, default=4200, help="host UDP port (default 4200)")
    parser.add_argument("--no-build", action="store_true", help="use the existing local image")
    parser.add_argument("--play", action="store_true", help="also launch the game using the local lobby")
    parser.add_argument("--game", type=Path, help="client executable for --play (defaults to x64 Debug or installed)")
    args = parser.parse_args()
    # Keep the installation root even if Data itself is a symlink or junction.
    data = (args.data_dir or game_data()).absolute()
    if not data.is_dir() or data != data.parent / "Data":
        parser.error(f"Cannot locate {data}. Pass --data-dir with the path to your game's Data directory.")
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    if args.game and not args.play:
        parser.error("--game requires --play")
    game = (args.game or (BUILT_GAME if BUILT_GAME.is_file() else data.parent / "bin" / GAME)).resolve()
    if args.play and not game.is_file():
        parser.error(f"Cannot locate {game}. Pass --game with the path to the updated executable.")

    # Isolate the local project from any production image tag and bind address in .env.
    env = dict(os.environ, BK2_BIND_IP="127.0.0.1", BK2_PORT=str(args.port), BK2_IMAGE="openbk2-server:local")
    build = "--no-build" if args.no_build else "--build"
    subprocess.run([*COMPOSE, "up", "-d", "--wait", "--wait-timeout", "60", build],
                   cwd=ROOT, env=env, check=True)
    pem = subprocess.check_output([*COMPOSE, "exec", "-T", "server", "cat", "/var/lib/openbk2/server.pem"],
                                  cwd=ROOT, env=env)
    install_pin(data, pem)
    print(f"Lobby ready on 127.0.0.1 UDP {args.port}")
    if args.play:
        # Keep the user's mod, profile and normal remote endpoint unchanged.
        client = dict(os.environ, OPENBK2_DATA_DIR=str(data.parent), OPENBK2_LOCAL_LOBBY_PORT=str(args.port))
        client.pop("BK2_SERVER_PIN", None)
        print(f"Launching {game}")
        subprocess.Popen([str(game)], cwd=game.parent, env=client)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
