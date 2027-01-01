# OpenBK2 lobby in Docker

## Play on this PC

Start Docker with Linux containers. Use a current game build with your game data,
Python 3.10+ and Docker Compose v2 or newer. From the repository root in PowerShell, run

```powershell
py -3 scripts/server/local.py --play
```

On Linux use `python3` in place of `py -3`. The first run downloads build dependencies
and builds `openbk2-server:local`. For an image already built or loaded on this PC,
skip the build with `py -3 scripts/server/local.py --no-build --play`. Omit `--play`
to start the server and copy the certificate without launching the game.

Choose **Multiplayer** and the **online** lobby in the updated client. Register a
new account with a unique nickname, a password of 12 to 256 bytes, an email and
a nonempty, unique CD key. The default configuration skips CD-key allowlist
checking. Use custom games. LAN play is separate and Ladder is disabled.

The helper waits for a healthy lobby at `127.0.0.1` on UDP `4200`. It copies only
the public certificate to `Data/server.pem` and refuses to overwrite a different
pin. The game directory is never mounted into the container. The launched client
uses online protocol 3 and the chosen local port for this process only. This
overrides any remote endpoint in a mod or profile. Launching the game normally
uses the configured endpoint again, which must have its own matching pin.

- The helper finds `Data` under `OPENBK2_DATA_DIR` (the installation root),
  then the x64 Debug CMake install prefix, then `Versions/Current`. It prefers
  a current x64 Debug build tree executable and otherwise uses `bin/Game` or
  `bin/Game.exe` in the installation. Old clients cannot connect.
- Pass paths explicitly if needed. `--data-dir` takes the actual Data directory.
  `--port` changes the published UDP port and the launched client's port together.

```powershell
py -3 scripts/server/local.py --no-build --play --port 4300 --data-dir "D:\OpenBK2\Data" --game "D:\OpenBK2\bin\Game.exe"
```

## Operate the server

Run these commands from the directory containing `compose.yaml`. Closing the game
leaves the lobby running.

| Action | Command |
| --- | --- |
| Check status and published UDP port | `docker compose ps` |
| Follow startup and connection logs | `docker compose logs -f --tail 50 server` |
| Stop the lobby | `docker compose stop` |
| Start the stopped container | `docker compose start` |
| Remove the container and keep its volume | `docker compose down` |
| Start or recreate from an existing image | `docker compose up -d --wait --no-build` |
| Build from the repository and start | `docker compose up -d --wait --build` |
| Check certificate dates and fingerprint | `docker compose exec server openssl x509 -in server.pem -noout -dates -fingerprint -sha256` |

The local project is named `openbk2`. Its [named volume](https://docs.docker.com/engine/storage/volumes/)
`openbk2_lobby-data` lives at `/var/lib/openbk2` inside the container.
**Do not run `docker compose down -v` on a lobby you want to keep.** Deleting
the volume loses the accounts, login realm, server identity and configuration.

On first boot the image provisions `server.xml`, `Messages/`, an ML-DSA-65
certificate and private key. The native server creates `nivalnet-secure.db`
and its SQLite schema. The old database is never imported. Existing volumes
keep their configuration across upgrades. One server process owns the volume
at a time. The service runs as UID and GID 10001 with a read-only container
filesystem under Compose. The health check tests certificate expiry and the
bound UDP socket. A successful account login also exercises the database and DTLS.

## Deploy the tested image on a Linux host

Use a separate deployment directory and volume. The exported Linux AMD64 bundle
contains `openbk2-server.tar`, `compose.yaml` and this guide. If you already have
the bundle, skip the export step. To export your own build from the repository, run

```sh
docker compose build server
docker image save -o openbk2-server.tar openbk2-server:local
```

Transfer the [saved image](https://docs.docker.com/reference/cli/docker/image/save/)
and `compose.yaml` to the deployment directory. Verify the archive checksum against
the build machine via a trusted channel. Load the archive and give this release
its own tag on the destination.

```sh
docker image load -i openbk2-server.tar
docker image tag openbk2-server:local openbk2-server:release-1
```

Create a new `.env` beside `compose.yaml` on that host. Choose the specific host
IPv4 address that should accept players or use `0.0.0.0` for all IPv4 interfaces.
The [default port binding](https://docs.docker.com/engine/network/port-publishing/)
is loopback only. Allow inbound UDP on the chosen host port at your firewall and
router. No TCP or database port is needed for players.

```dotenv
COMPOSE_PROJECT_NAME=openbk2-prod
BK2_IMAGE=openbk2-server:release-1
BK2_BIND_IP=0.0.0.0
BK2_PORT=4200
```

Start with [Compose](https://docs.docker.com/reference/cli/docker/compose/up/)
from the deployment directory. The `--no-build` switch uses the transferred image.
The server starts without any source tree or host Python installation.

```sh
docker compose up -d --wait --no-build
docker compose ps
docker compose cp server:/var/lib/openbk2/server.pem ./server.pem
```

Distribute **only the production `server.pem`** over a trusted channel. A new
volume generates its own identity. Install that public certificate at
`<game>/Data/server.pem` or set `BK2_SERVER_PIN` to its absolute path for a
specific client process. Configure `NivalNetIP` to the reachable server name or
IPv4 address, `NivalNetPort` to the published UDP port and `NetGameVersion` to
`3`. Start the updated game normally. The local helper always targets loopback.
Direct peer and LAN traffic remain outside lobby DTLS.

Keep the production project name stable across upgrades. Back up first, load
and tag the next image, change only `BK2_IMAGE` in `.env` and repeat the
`up` command. Check the logs and test a login before inviting players.

## Optional admin console

Administration is disabled on a fresh volume. To enable it, use these commands
from the Docker host. The generator prompts for a password twice and stores
an Argon2id verifier. The console listens on container loopback. Keep the TCP
port unpublished.

```sh
docker compose exec server python3 /opt/openbk2/online.py admin . operator
docker compose restart server
docker compose exec server python3 /opt/openbk2/online.py console operator
```

Type `help` or `quit`. Anyone with Docker daemon access can read the entire
volume, so restrict host access accordingly.

## Backup, restore and certificate renewal

For the default SQLite installation, take a **stopped** backup of the whole
volume. Protect the backup like a private key and store an encrypted copy off
the host. These binary redirections are for a Linux shell. Use a fresh backup
file name each time.

```sh
umask 077
docker compose stop
docker compose run --rm --no-deps -T --entrypoint tar server -C /var/lib/openbk2 -cf - . > lobby-backup.tar
tar -tf lobby-backup.tar
docker compose start
```

To restore, use an empty volume in a new project with the same image, before
the first `up`. Stop the old lobby before binding its port. Verify the
certificate fingerprint and log in with an existing account.

```sh
docker compose run --rm --no-deps -T --entrypoint tar server -C /var/lib/openbk2 -xf - < lobby-backup.tar
docker compose up -d --wait --no-build
```

Certificates expire after 365 days. Schedule renewal in advance. Take a backup
and stop the service. In the following interactive shell, generate a new pair
before replacing either file. Proceed only if generation succeeds. Keep the
database and its login realm intact.

```sh
docker compose run --rm --no-deps --entrypoint sh server
umask 077
mkdir renewal && python3 /opt/openbk2/online.py identity renewal
mv renewal/server.key renewal/server.pem . && rmdir renewal
exit
```

Start the service and export the new public certificate as above. Redistribute
it securely to all clients. If an identity is unexpectedly missing on startup,
restore the volume. If the local helper reports a different pin, compare the
fingerprints and move the old pin to a safe location before switching.

## Developer check

Build the image and the current `TestClient` first. Run the following from the
repository root, substituting your actual executable. This uses a random local
project and disposable volume. It checks registration, a private room join,
container recreation, the certificate and a returning login.

```sh
python3 scripts/server/test_docker.py --client /path/to/TestClient
```

The repository's `OBK2_Examples/ExampleServerConfig/README.md` covers the native
configuration, optional external MariaDB and account policy. Back up any external
database separately.
