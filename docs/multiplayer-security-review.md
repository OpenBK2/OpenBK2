# OpenBK2 multiplayer security changes

Use the [server setup guide](../OBK2_Examples/ExampleServerConfig/README.md)
for dependencies, provisioning, pin distribution, account setup, administration
and verification. Deploy matching clients and servers. **Start with a fresh
database and new credentials.** No account migration or legacy password
comparison is supported.

## What changed

| Boundary | Current behavior |
| --- | --- |
| Lobby and relay | [DTLS 1.3](https://docs.openssl.org/4.1/man7/ossl-guide-dtlsv13/) wraps the reliable UDP driver, including its login, acknowledgements and socket registration. Server address validation, bounded sessions, handshake deadlines and per-connection driver ownership are enabled. |
| Server identity | The client trusts a supplied self-signed ML-DSA-65 leaf and checks that the received certificate matches it. Both DTLS and admin TLS require X25519MLKEM768 and ML-DSA-65. There is no plaintext or classical-only fallback. |
| Player credentials | Argon2id runs on the client and again with a fresh independent salt on the server. No original player password field is serialized. Login failure messages are generic. Recovery is disabled. |
| Administration | The optional console requires TLS 1.3, a pinned certificate and a provisioned admin user. It defaults to loopback, permits an explicit IPv4 bind, limits authentication attempts and expires idle sessions. The Python tool also derives the admin secret before sending it. |
| Persistence | SQLite and MariaDB use bound statement parameters. Account creation is a single insert with unique nickname and CD key constraints. A verified account and successful DB operations are required before the session goes online. Schema management is separate for MariaDB. |
| Session policy | A second DTLS socket receives a random token which the already logged-in client redeems once over the lobby connection within 20 seconds. The server takes the address from the secondary socket. The lobby restricts forwarding to members of the same room and checks host-only operations against server-held ownership. |
| Input and resource limits | Wire packet types, nested relay envelopes, stream lengths and allocation budgets are checked. Driver events are local. Online frames are capped at 4 MiB, control frames at 64 KiB and login frames at 2 KiB. Online compression is disabled. Direct compressed packets have an expansion limit and require a successful length-checked decode. |
| Logging and features | Packet diagnostics use packet types. Credentials, SQL values and room passwords are omitted from normal logs. The server no longer starts the ranked service, handles Ladder results or writes ranked statistics. The lobby disables Ladder and statistics controls. |

### Password handling

The public login realm is 32 random bytes, stored once per database as 43
unpadded Base64 characters. The client computes SHA-256 over the ASCII domain
`OpenBK2 game login v1` followed by a newline, the fixed-length realm and the
exact nickname bytes. The first 16 bytes provide the Argon2id salt. This keeps
the salt stable across certificate rotation. Admin setup instead generates a
random 16-byte client salt for the configured username.

Both stages of both login flows use Argon2id v19, 64 MiB, three iterations, one
lane and a 32-byte result. The first result travels as unpadded Base64 inside
the authenticated channel. The server stores only a PHC-encoded second-stage
verifier with its own random 16-byte salt. It rejects unexpected parameters.
The server admits at most two concurrent game password jobs, 120 per minute
globally, 20 per IP and six per account. The admin worker is separate.

**The first-stage hash is itself a reusable credential.** A compromised server
could capture it. Use a unique password for each service. The minimum password
length is enforced in the standard clients, since a server receiving only a
derived value cannot check the original password's strength. The optional
remember-login feature still relies on the operating system credential store.
Room passwords are separate access codes visible to the lobby during room setup.

### Remaining work and release checks

- Direct match traffic and LAN play deliberately retain their existing UDP
  transport. DTLS protects client-server paths only. Relay encryption terminates
  at the lobby. Plan separate authenticated peer transport before relying on
  peer identity or confidentiality. A client can still send dishonest game data.
- Keep the private key, INI, database and old backups under restrictive access
  controls. Rotate the key pair and distribute updated pins before expiry.
  Restrict remote administration at the firewall. Monitor service and database
  health. Arrange separate revocable remembered-login tokens in a future release.
- Run the documented integration test, the transport, serialization and recovery
  suites and a real GUI match on each supported OS. Exercise remote MariaDB
  certificate verification, outage recovery, concurrent registration and load
  on the intended deployment. Database calls are synchronous with finite timeouts.
  These changes do not constitute a complete security audit or a load test.

## Original review of the pre-upgrade sources

The following findings and recommendations refer to revision `0de9bb834`.
They are retained as a historical baseline. The deployment choices above
supersede the proposed password migration, ranked mode and direct-peer work.
Source links below point to the working tree and may show the updated code.

This is a static review of the CMake sources at `0de9bb834`. It covers the online lobby,
relay, shared protocol and relevant client code. It does not establish which ports are
reachable on a particular deployment, what any live database contains, or whether any
credentials have been compromised. No live service or historical binary was tested.
Source references are relative to [Engine/Sources](../Versions/Temporary/Engine/Sources).

### 1. Contain exposure now

**Administration.** The server creates a separate TCP console. It listens on all IPv4
interfaces and accepts administrative commands without authentication. Setting
`TerminalPort` to zero asks the OS for a port. The listener remains enabled.
See the [server configuration guide](../OBK2_Examples/ExampleServerConfig/README.md#administration-and-optional-messages)
and [Server/Terminal.cpp](../Versions/Temporary/Engine/Sources/Server/Terminal.cpp).

- Block external access to the console at the host firewall now. Players only need the
  lobby's UDP service. Make the console disabled by default with an explicit enable flag.
- Prefer local IPC with OS access controls. If retaining TCP, bind to loopback, authenticate
  administrators, authorize commands and record actions. [OpenSSH](https://www.openssh.com/)
  is suited to remote administration through a protected tunnel.

**Logs and diagnostics.** The client passes outgoing packets to a generic formatter that
includes string fields. The server can log packets after processing them. Whether packet
logs are written depends on build flags. Separately, TestClient echoes account credentials
and the server's game listing includes room passwords. Room and account passwords serve
different purposes. Neither belongs in diagnostics.

- Replace packet dumps and full SQL traces with an allowlist of event type, opaque ID,
  size, outcome and elapsed time. Apply the same rules in debug builds and test tools.
  Keep passwords, verifiers, CD keys, tokens and email addresses out of output.
- Restrict existing logs, support bundles, backups and database journals. Review retention
  and arrange resets through a secure channel where credentials may have been exposed.
  See [OWASP logging guidance](https://cheatsheetseries.owasp.org/cheatsheets/Logging_Cheat_Sheet.html).

Review the [client](../Versions/Temporary/Engine/Sources/Client/ServerClient.cpp) and
[server](../Versions/Temporary/Engine/Sources/Server/Server.cpp) calls into
[NetLogger](../Versions/Temporary/Engine/Sources/Server_Client_Common/NetLogger.cpp) and
[LogSaver](../Versions/Temporary/Engine/Sources/Server_Client_Common/LogSaver.cpp).
Cover [room listings](../Versions/Temporary/Engine/Sources/Server/GameLobby.cpp) and
[TestClient](../Versions/Temporary/Engine/Sources/TestClient/TestClient.cpp) separately.

### 2. Protect the whole connection

The [game](../Versions/Temporary/Engine/Sources/GameX/MPManagerModeNivalNet.cpp) passes
the entered password through the [client connection processor](../Versions/Temporary/Engine/Sources/Client/ConnectServerProcessor.cpp)
into [CCheckConnectAnswerPacket](../Versions/Temporary/Engine/Sources/Server_Client_Common/LoginPackets.h).
The connection challenge accompanies the password.
[CNet](../Versions/Temporary/Engine/Sources/Server_Client_Common/Net.cpp) serializes and optionally compresses messages for the
reliable UDP driver. I found no authenticated encryption or server certificate verification
on this path. Reliability and compression provide no confidentiality.

**For the existing reliable UDP driver**, put
[DTLS 1.3](https://www.rfc-editor.org/rfc/rfc9147.html) between the
[driver](../Versions/Temporary/Engine/Sources/Net/NetA4.cpp) and
[UDP socket](../Versions/Temporary/Engine/Sources/Net/LinksManager.cpp).
Protect entire datagrams, including acknowledgements and connection control. Use the
library's address validation and anti-replay support. Account for record overhead in the
datagram size budget. Verify support in the exact Windows and Linux library versions.
For example, [OpenSSL 3.5](https://docs.openssl.org/3.5/man3/SSL_CTX_set_min_proto_version/)
supports TLS 1.3 and lists DTLS through 1.2.

If replacing the reliable transport, [QUIC streams](https://www.rfc-editor.org/rfc/rfc9000.html#section-2)
provide ordered delivery over UDP with [TLS 1.3](https://www.rfc-editor.org/rfc/rfc9001.html).
Keep application framing and remove redundant transport retransmission on this path.

- Verify the certificate chain and [configured DNS name or IP address](https://www.rfc-editor.org/rfc/rfc9525.html)
  before sending credentials. For private servers, provide an explicit trust setup.
  Release a new network version. Reject plaintext fallback and disable early data (0-RTT).
- Cover the persistent lobby connection and the separate peer socket registration.
  Direct player traffic has its own security boundary. Authenticate each pair with
  short-lived, room-scoped credentials issued through the secured lobby. Protect direct
  traffic and authorize relay traffic even during recovery. Preserve the sequence and
  duplicate handling in `Client/PeerSessions.cpp` across [route changes](multiplayer-networking.md).

### 3. Replace plaintext account storage

[Server/clients.cpp](../Versions/Temporary/Engine/Sources/Server/clients.cpp) escapes
the password for SQL, inserts it into `users.password` and reads it back.
[Server/ControlLobby.cpp](../Versions/Temporary/Engine/Sources/Server/ControlLobby.cpp)
compares that value directly with the supplied
string. A static client hash accepted by direct comparison would itself be a reusable
login credential.

1. Send the password only over the verified channel. Hash and verify **on the server**
   with Argon2id and a fresh random salt per password. Store the encoded verifier with
   algorithm, parameters and salt. [Libsodium](https://doc.libsodium.org/password_hashing/default_phf)
   supplies generation, verification and rehash checks. [OWASP](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html)
   gives a starting minimum of 19 MiB, two iterations and one lane. Benchmark on the
   target host. Use scrypt if Argon2id is unavailable.
2. Limit login and registration work per account, source and server before expensive
   hashing. Run hashing on a bounded worker pool separate from the lobby loop. Check
   that the original session is still valid when the result returns.
3. Add a versioned migration for both backends. SQLite uses `TEXT` in
   `Server/SqliteSchema.inc`. The [historical MySQL schema](../Versions/Server/nivalnet/dbstruct.sql)
   uses `VARCHAR(20)`, too short for the encoded verifier. Check the deployed schema.
   Use a dedicated verifier column with ample space, such as `VARCHAR(255)` or `TEXT`.
   Deploy the bound account queries and transaction support in section 4 before importing accounts.
4. For disposable accounts, start fresh. For retained accounts, migrate trusted records
   offline under restricted access or require a reset through verified account ownership.
   Preserve the legacy password bytes during conversion. Remove plaintext and the old
   comparison path, including from the restore procedure. Hashing old passwords cannot
   undo earlier disclosure.
5. Use [generic login failures and throttling](https://cheatsheetseries.owasp.org/cheatsheets/Authentication_Cheat_Sheet.html).
   Recovery currently distinguishes account and email states but does not complete a reset.
   Disable it until [single-use, expiring reset tokens](https://cheatsheetseries.owasp.org/cheatsheets/Forgot_Password_Cheat_Sheet.html)
   and verified recovery addresses are available. For remembered logins, keep the existing
   Windows Credential Manager and Linux Secret Service integration, storing a revocable
   token scoped to the server and account.

### 4. Make database operations safe to retry or fail

**SQL injection assessment.** The account queries reviewed in `Server/clients.cpp` use
backend-specific escaping. MariaDB uses `mysql_real_escape_string` and SQLite doubles
quotes. SQLite prepares the already assembled SQL string. No working injection was
established. The risk is that every caller of `IDatabase` must correctly distinguish
data from SQL syntax.

- Add typed bound parameters to [IDatabase](../Versions/Temporary/Engine/Sources/Server/Database.h)
  and implement them in [DatabaseSqlite.cpp](../Versions/Temporary/Engine/Sources/Server/DatabaseSqlite.cpp)
  and [DatabaseMariaDb.cpp](../Versions/Temporary/Engine/Sources/Server/DatabaseMariaDb.cpp).
  Use [SQLite bindings](https://www.sqlite.org/c3ref/bind_blob.html)
  and [MariaDB statement bindings](https://mariadb.com/docs/connectors/mariadb-connector-c/api-prepared-statement-functions/mysql_stmt_bind_param).
  Start with accounts, then cover social lists, statistics and results. Map dynamic
  column names to [fixed, approved identifiers](https://cheatsheetseries.owasp.org/cheatsheets/SQL_Injection_Prevention_Cheat_Sheet.html).
- Make registration one transaction. Replace `SELECT MAX(...)` with a generated ID from
  the insert on the same connection. Enforce unique account identity and roll back on
  any failure. Return an explicit outcome from registration. Mark a session online only
  after a successful commit or verified login. Distinguish database errors, missing
  rows and empty values internally.
- The common query helper retries writes as well as reads. Retry only operations known
  to be safe to repeat. The database health check in `Server/Server.cpp` waits in a
  loop on the main server thread. Use bounded reconnect backoff, report degraded health
  and refuse authentication while the database is unavailable.
- The MariaDB configuration supplies a fixed username and an empty password, and the
  server adds statistics columns at runtime. Use protected credential configuration
  or local OS authentication, verify TLS for remote databases and move schema changes
  to a separate migration role. Limit SQLite file and directory access to the service
  account and authorized backup operators. See [OWASP database guidance](https://cheatsheetseries.owasp.org/cheatsheets/Database_Security_Cheat_Sheet.html).

### 5. Enforce protocol and match boundaries

**Packet decoding.** The UDP driver already validates stream bundles and
`CNetSaver::ReadPacketBytes` checks the remaining bytes before allocation.
Use that pattern consistently for strings, containers and nested packets in
[NetSaver.cpp](../Versions/Temporary/Engine/Sources/Server_Client_Common/NetSaver.cpp).
Give each message type a byte and element budget. Check arithmetic before allocation.
In [ZipPacket.cpp](../Versions/Temporary/Engine/Sources/Server_Client_Common/ZipPacket.cpp),
cap expanded output, require
zlib success and verify the actual length. Reject the entire message on error before
dispatch. Use runtime checks in every build. Keep compression off for authentication.

**Session and relay permissions.** `CNet::ReceivePacket` assigns the sender from the
driver. The server distinguishes online clients in the main dispatcher. Keep those
controls and add a single [authorization policy](https://cheatsheetseries.owasp.org/cheatsheets/Authorization_Cheat_Sheet.html)
for each message type, direction and connection state. Keep server-internal events out
of the wire protocol. Bind peer registration to a short-lived, single-use grant from
the logged-in session. Check both players' current room membership for forwarding.
Revoke grants on departure, bound queued bytes and cap setup, chat and relay work
per session and globally. Preserve the separate registration socket used for NAT traversal.

**Ranked results.** `Server/LadderLobby.cpp` already compares reported winners and races.
The [lobby](../Versions/Temporary/Engine/Sources/Server/CMakeLists.txt) does not simulate
the match. Only accept reports from the recorded roster for that match. Validate every
player, team, race and statistic against server-owned limits. Apply XP once per match
in a transaction and keep disputed results out of rankings. Peer agreement alone cannot
prove that a match was played honestly. Consider replay verification for competitive play.

### Release checks

Run these on Windows and Linux with synthetic accounts, including both SQLite and
MariaDB for account tests. The checks below are proposed acceptance criteria.

| Area | Pass condition |
| --- | --- |
| Administration | A default installation opens no console listener. Only authorized administrators can use an enabled console. |
| Secrets | A distinctive test password, room password, CD key and token never appear in application logs, test output or SQL diagnostics. Only encoded password verifiers persist in the active account store. |
| Transport | An untrusted or mismatched certificate stops login before credential submission. A legacy connection cannot negotiate a plaintext fallback. |
| Accounts | Identical passwords produce distinct verifiers. Migration preserves account IDs and standings. Interrupted registration leaves no online session or partial account. |
| Database | Quoted and non-ASCII values round-trip as data. Duplicate registration has one winner. A database outage leaves networking responsive. |
| Protocol | Invalid or over-budget data is rejected without changing state. Only authorized peers exchange room traffic. Repeated results award XP once. |
| Gameplay | Registration, direct connection, relay fallback and recovery preserve command order and deliver each command once, including under packet loss. |

Extend `Net/test/NetTransport.cpp`, `Server_Client_Common/test/NetSaverWideStrings.cpp`,
`Client/test/PeerGamePacketReader.cpp` and `Client/test/ClientConnectionRemoval.cpp`.
Add a server integration fixture with temporary databases for registration, permissions
and result persistence. Keep network timing and credential work outside deterministic
simulation and replay logic.
