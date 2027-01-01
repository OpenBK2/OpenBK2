"""Provision a lobby identity, generate admin.ini, or connect to its TLS console."""

import argparse
import base64
import getpass
import ipaddress
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import tempfile
import threading


def identity(args):
    """The public certificate is the file distributed to players."""
    key = args.directory / "server.key"
    cert = args.directory / "server.pem"
    if key.exists() or cert.exists():
        raise SystemExit("Identity already exists. Refusing to replace pinned keys.")
    with tempfile.TemporaryDirectory(dir=args.directory) as work:
        config = Path(work) / "req.cnf"
        config.write_text("[req]\ndistinguished_name=dn\n[dn]\n", encoding="ascii")
        private = Path(work) / "key"
        public = Path(work) / "cert"
        subprocess.run(
            [args.openssl, "req", "-config", str(config), "-new", "-x509",
             "-newkey", "ML-DSA-65", "-noenc", "-days", "365",
             "-subj", "/CN=OpenBK2", "-addext", "basicConstraints=critical,CA:FALSE",
             "-addext", "keyUsage=critical,digitalSignature", "-addext", "extendedKeyUsage=serverAuth",
             "-keyout", str(private), "-out", str(public)],
            check=True,
        )
        for path, source in ((key, private), (cert, public)):
            with path.open("xb") as stream:
                stream.write(source.read_bytes())
    print(f"Distribute only {cert} over a trusted channel. Keep {key} private.")


def credentials(args):
    if not re.fullmatch(r"[A-Za-z0-9_.-]{1,64}", args.username):
        raise SystemExit("Use 1-64 letters, digits, underscores, dots or hyphens.")
    password = getpass.getpass("Administrator password: ")
    if not 12 <= len(password.encode()) <= 256 or any(c in password for c in "\t\r\n\0"):
        raise SystemExit("Use 12-256 UTF-8 bytes without tabs or newlines.")
    return password


def admin_secret(password, salt):
    from argon2.low_level import Type, hash_secret_raw

    if not re.fullmatch(r"[a-f0-9]{32}", salt):
        raise SystemExit("Invalid admin salt.")
    raw = hash_secret_raw(password.encode(), bytes.fromhex(salt), 3, 65536, 1, 32, Type.ID)
    return base64.b64encode(raw).decode("ascii").rstrip("=")


def admin(args):
    from argon2 import PasswordHasher, Type

    password = credentials(args)
    if getpass.getpass("Repeat password: ") != password:
        raise SystemExit("Passwords differ.")
    salt = secrets.token_hex(16)
    verifier = PasswordHasher(time_cost=3, memory_cost=65536, parallelism=1,
                              hash_len=32, salt_len=16, type=Type.ID).hash(admin_secret(password, salt))
    with (args.directory / "admin.ini").open("x", encoding="ascii", newline="\n") as config:
        config.write(f"[admin]\nusername={args.username}\nsalt={salt}\nverifier={verifier}\nbind={args.bind}\n")


def console(args):
    # Use the same PQ-capable OpenSSL as the server, regardless of Python's SSL version.
    command = [args.openssl, "s_client", "-connect", f"{args.host}:{args.port}",
               "-tls1_3", "-groups", "X25519MLKEM768", "-sigalgs", "mldsa65",
               "-no-CAfile", "-no-CApath", "-no-CAstore", "-verify_return_error",
               "-verifyCAfile", str(args.pin), "-servername", "OpenBK2", "-nocommands", "-quiet"]
    password = credentials(args)
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        # Bound the greeting and authentication waits even if the destination
        # never responds. Authentication completes before command input starts.
        timeout = threading.Timer(25, process.kill)
        timeout.start()
        reader = None
        try:
            greeting = process.stdout.readline(64)
            if not greeting.startswith(b"SALT "):
                raise SystemExit("TLS handshake or certificate verification failed.")
            derived = admin_secret(password, greeting[5:].strip().decode("ascii"))
            process.stdin.write(f"{args.username}\t{derived}\n".encode())
            process.stdin.flush()
            if process.stdout.readline(64).strip() != b"OK":
                raise SystemExit("Authentication or certificate verification failed.")
            timeout.cancel()
            print("Authenticated. Type help or quit.")

            def receive():
                for line in process.stdout:
                    print(line.decode("utf-8", "replace").rstrip(), flush=True)

            reader = threading.Thread(target=receive, daemon=True)
            reader.start()
            for line in sys.stdin:
                if line.strip() == "quit" or process.poll() is not None:
                    break
                process.stdin.write(line.encode())
                process.stdin.flush()
        finally:
            timeout.cancel()
            if process.poll() is None:
                process.terminate()
            process.wait()
            if reader is not None:
                reader.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl", help="Path to OpenSSL 4.1.1")
    commands = parser.add_subparsers(required=True)
    create = commands.add_parser("identity")
    create.add_argument("directory", type=Path)
    create.set_defaults(action=identity)
    configure = commands.add_parser("admin")
    configure.add_argument("directory", type=Path)
    configure.add_argument("username")
    configure.add_argument("--bind", type=ipaddress.IPv4Address, default="127.0.0.1")
    configure.set_defaults(action=admin)
    connect = commands.add_parser("console")
    connect.add_argument("username")
    connect.add_argument("--host", default="127.0.0.1")
    connect.add_argument("--port", type=int, default=4210)
    connect.add_argument("--pin", type=Path, default=Path("server.pem"))
    connect.set_defaults(action=console)
    args = parser.parse_args()
    args.action(args)


if __name__ == "__main__":
    os.umask(0o077)
    main()
