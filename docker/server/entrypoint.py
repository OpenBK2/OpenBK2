"""First-boot setup and readiness check for the Linux lobby image."""

import fcntl
import os
from pathlib import Path
import shutil
import subprocess
import sys
from types import SimpleNamespace
import xml.etree.ElementTree as ET


APP = Path("/opt/openbk2")
STATE = Path("/var/lib/openbk2")
OPENSSL = "/usr/local/bin/openssl"


def check_certificate():
    subprocess.run([OPENSSL, "x509", "-in", str(STATE / "server.pem"),
                    "-noout", "-checkend", "0"], check=True, stdout=subprocess.DEVNULL)


def health():
    # Check the actual UDP listener without opening a new DTLS session at every probe.
    check_certificate()
    port = int(ET.parse(STATE / "server.xml").findtext("Port", "4200"))
    with open("/proc/net/udp", encoding="ascii") as sockets:
        next(sockets)
        if not any(row.split()[1] == f"00000000:{port:04X}" for row in sockets):
            raise SystemExit("Lobby UDP socket is not bound.")


def start():
    from online import identity

    os.umask(0o077)
    # Keep the exclusive lock across exec, including during schema creation.
    lock = (STATE / ".lock").open("a")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise SystemExit("Another lobby is using this data volume.")
    os.set_inheritable(lock.fileno(), True)

    marker = STATE / ".initialized"
    if not (STATE / "server.pem").exists() or not (STATE / "server.key").exists():
        if marker.exists() or (STATE / "nivalnet-secure.db").exists():
            raise SystemExit("Missing server identity. Restore the certificate and key from backup.")
        # The same generator as a native installation refuses partial key pairs.
        identity(SimpleNamespace(directory=STATE, openssl=OPENSSL))
    check_certificate()
    for name in ("server.xml", "Messages"):
        target = STATE / name
        if not target.exists():
            if marker.exists():
                raise SystemExit(f"Missing {name}. Restore the data volume from backup.")
            source = APP / "defaults" / name
            if source.is_dir():
                shutil.copytree(source, target)
            else:
                shutil.copyfile(source, target)
    # The native server resolves its XML, identity and SQLite path from bin/..
    (STATE / "bin").mkdir(exist_ok=True)
    os.chdir(STATE / "bin")
    # Refuse to turn an incomplete restore into an empty lobby with the same pin.
    config = ET.parse(STATE / "server.xml")
    if marker.exists() and config.findtext("DatabaseBackend") == "sqlite" and not sys.argv[1:]:
        database = Path(config.findtext("DatabaseFile", "../nivalnet-secure.db"))
        if not database.is_file() or not database.stat().st_size:
            raise SystemExit("Missing SQLite database. Restore the data volume from backup.")
    marker.touch(exist_ok=True)
    sys.stdout.flush()
    server = str(APP / "bin" / "Server")
    os.execv(server, [server, *sys.argv[1:]])


if __name__ == "__main__":
    if sys.argv[1:] == ["health"]:
        health()
    else:
        start()
