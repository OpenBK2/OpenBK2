# Running the OpenBK2 online lobby

Use the updated Server, game and TestClient together. Older online clients cannot
connect. The service provides registration, chat, custom games, peer introduction
and relay. Ladder and its statistics buttons are disabled. Direct player-to-player
UDP and LAN play remain unencrypted. See [the security changes](../../docs/multiplayer-security-review.md).

For an automatically provisioned SQLite lobby, follow the
[Docker setup and deployment guide](../../docs/docker-server.md).

## Build and provision

Build the `Server` and game targets with the usual project presets. Keep
`BUILD_SERVER=ON` for the server. On Windows use the Visual Studio developer
environment with its CMake, nmake and a [native Windows Perl](../../Contributing.md#visual-studio-2026). On Linux
install Perl, a C compiler and GNU Make in addition to the project's usual
dependencies. The build downloads and checks the SHA-256 digest of
[OpenSSL 4.1.1](https://github.com/openssl/openssl/releases/tag/openssl-4.1.1)
and builds static libraries and an OpenSSL CLI under `<build>/online-tls`.
The first build takes longer. A prebuilt matching static prefix with `include/`
and `lib/` can be supplied with `-DBK2_OPENSSL_ROOT=/absolute/path`.

Use a **new private directory** for the server. Copy [server.xml](server.xml)
to it, optionally copy [Messages](Messages), and put Server and its runtime
libraries in a `bin` subdirectory. Limit directory access to the service account
and authorized operators. On Windows apply a private ACL before generating keys.
On Linux use a private directory and run the service with `umask 077`.

From the repository root, using Python 3.10+ and the new OpenSSL CLI on PATH,
run these commands. Replace `my-server` with the directory you created.

```sh
python scripts/server/online.py identity my-server
python -m pip install argon2-cffi
python scripts/server/online.py admin my-server operator
```

Only the first command is required for a lobby without administration.
Use `python scripts/server/online.py --openssl /path/to/openssl ...` if another
version is on PATH. Use `openssl.exe` on Windows. The utility refuses to
overwrite credentials. The admin generator prompts twice with echo disabled.

```text
my-server/
    server.xml
    server.key                 private ML-DSA-65 key, server only
    server.pem                 public self-signed certificate, also the client pin
    admin.ini                  optional admin user, public salt, verifier and bind IP
    Messages/                  optional broadcast XML
    bin/                       process working directory
        Server                 or Server.exe and its runtime libraries
    nivalnet-secure.db          created on first successful SQLite setup
```

Start the process **from bin**. Run `./Server` on Linux or `.\Server.exe`
in PowerShell. All paths are relative to the process working directory.
Check for the server startup message and the expected admin status. A missing
or mismatched key pair prevents the online service from starting. Stop with
Ctrl+C or SIGTERM on Linux.

## Connecting game clients

Distribute **only server.pem** through a trusted channel. Install it as
`<game>/Data/server.pem` or point `BK2_SERVER_PIN` at its absolute path.
Keep the pin in a location protected from modification by other users and mods.
No trust-on-first-use prompt or plaintext fallback is available. The certificate
expires after 365 days. To rotate, generate a new identity in an empty private
directory, replace the server pair during downtime, distribute the replacement
pin securely and restart. Keep the existing secure database and its login realm.

Allow inbound IPv4 **UDP 4200** for players, forwarding it on the router as needed.
The game uses `NivalNetIP`, `NivalNetPort` and `NetGameVersion` from its
`MultiplayerConsts` resource, falling back to `Profiles/game.cfg`. See the
[connection settings example](../MultiplayerConnectionSettings/README.md).
For a local test with the example server use these profile values if no resource
overrides them.

```text
setvar NivalNetIP = 127.0.0.1
setvar NivalNetPort = 4200
setvar NetGameVersion = 3
```

For remote players use the server's reachable IPv4 address or DNS name.
Register a **new** account with a new password. Client input must be 12-256 bytes.
Account names and CD keys must be unique. Keep the optional CD-key allowlist
empty only when `CheckCDKeyIsValid` is zero. Registration also supplies an
email address. Recovery is disabled. Choose a separate disposable room password
if a custom room requires one. The lobby handles room passwords in memory.

## Database

The default is SQLite, with a new file beside the XML. The server must have
permission to create the file and journal. **Leave the old database offline
and untouched.** Do not reuse the historical schema, import plaintext accounts
or copy old password fields. Protect historical backups and logs. Existing
players register again. Back up the entire secure database, including
`login_realm`. Losing that row prevents verification of existing accounts.

For MariaDB or MySQL create a new empty database, apply [mariadb.sql](mariadb.sql)
once as the schema owner and set `DatabaseBackend` to `mysql`. Configure
`MySQLServer` and `MySQLDBName`. Supply `BK2_DB_USER` and `BK2_DB_PASSWORD`
through the service's protected environment. For a remote database also set
`BK2_DB_CA` to the CA file for the database server. Use the certificate's
matching hostname. The DB connector uses its own platform TLS implementation.
The runtime user needs SELECT and INSERT on accounts and login_realm, SELECT
on validcdkeys, SELECT, INSERT and DELETE on friendlist and ignorelist, and
INSERT on serverlog. Reserve schema changes and allowlist management for a
separate operator. If database connectivity is lost, the health check attempts
reconnection once per minute without replaying writes.

Command-line overrides are `--sqlite`, `--database sqlite|mysql` and
`--database-file PATH`. Use a fresh file for a separate installation.

## Administration and optional messages

No `admin.ini` or `TerminalPort=0` disables the listener. The generated default
listens on **127.0.0.1 TCP 4210**. Keep this port private. For remote operation
choose a specific local interface explicitly, for example
`python scripts/server/online.py admin my-server operator --bind 192.0.2.10`.
Restrict access in the host firewall. To rotate the admin credential, stop the
service, move the old INI into protected storage, generate a replacement and
restart. Changing the password does not require changing the server certificate.

Use the Python client with a trusted copy of the public certificate. Add
`--host HOST --port PORT` when needed. It uses the OpenSSL CLI for TLS 1.3,
prompts for the admin password and sends a derived credential. The server
accepts one console session at a time and closes idle sessions after five minutes.

```sh
python scripts/server/online.py console operator --pin my-server/server.pem
```

| Command | Effect |
| --- | --- |
| `help` | List commands |
| `clients` or `clients custom` | List online or custom lobby players |
| `client_state PlayerName` | Inspect a player |
| `games custom` | List rooms without passwords |
| `statistics` | Display runtime counters |
| `kick PlayerName` | Disconnect a player |
| `broadcast hello.xml` | Send [hello.xml](Messages/hello.xml) and replace the welcome text in memory |
| `broadcast empty.xml` | Clear the welcome text in memory |
| `reload_config` | Reload lobby timeouts, chat settings, welcome text and CD-key policy |
| `quit` | Close the Python client |

The example XML documents the settings. Keep the full case-sensitive
`Base` document. Times are milliseconds. Restart for changes to ports,
credentials, protocol version, database settings or statistics interval.

## TestClient

Use disposable credentials for TestClient. Its terminal accepts commands
through standard input, which an interactive terminal may echo. For the
optional pinger, set a positive `PingerPeriod` and a `PingerName` in
`client.xml`. Supply the password through `BK2_PINGER_PASSWORD` in the
process environment. Remove any obsolete `PingerPassword` XML field.

## Local verification

With `argon2-cffi` installed, run the following from the repository root,
substituting absolute executable paths. The test starts local processes in a
temporary directory, using disposable secrets, a temporary SQLite file and
ephemeral ports. It checks rejection of mismatched certificates and passwords,
registration and login across a restart, independent Argon2id verification,
room setup, console access, log redaction and refusal of a legacy schema.
The lobby binds all IPv4 interfaces, so run on an isolated test host. OpenSSL
prints verification errors during the expected rejection cases.

```sh
python scripts/server/test_online.py --server /path/to/Server --client /path/to/TestClient --openssl /path/to/openssl
```
