# How clients communicate in a multiplayer match

## Protected online connections

The lobby, relay and registration sockets require DTLS 1.3 and a pinned
server certificate. During registration the temporary DTLS connection receives
a one-time token. Its owner returns that token on the persistent, authenticated
lobby connection. The client then releases the registration session and keeps
the local UDP port for direct traffic. The direct and LAN paths remain unencrypted.
See the [server and client setup](../OBK2_Examples/ExampleServerConfig/README.md)
and [security changes](multiplayer-security-review.md).

## Direct first, with measured relay fallback (2026-11-24)

Online pairs prefer direct UDP. When joining a room, each pair gets two direct
attempts, each bounded at **15 seconds**, including peer login, identity, the
connection test and confirmation from both ends. A missing direct confirmation
uses up that attempt. After two failures the clients agree to use the server relay.
If a local endpoint is available, attempts use local, then public; otherwise
both use the public endpoint. Pairs are independent: one player can use a
direct connection to one opponent and relay to another.

The initiator still registers the retained peer socket with the server, and both
ends punch from their retained sockets. Bound local endpoints are exchanged before
login using `CClientGameConnectInfo` inside `CDirectPacketToClient`. This avoids a
public-address hairpin when two instances run on one PC or a reachable LAN. Local
address discovery has a one-second collection window. A normally responsive lobby
therefore reaches relay after roughly 31 seconds of unsuccessful peer setup,
plus relay testing and confirmation. Registration has its separate existing
20-second allowance and relay confirmation has 15 seconds. The 70-second peer
setup timer starts when the lobby returns the existing members in
`CAnswerConnectGame`.

Online Custom Missions also have a **90-second deadline** from the request to
create or join a room. It covers initial socket registration, the lobby reply,
peer setup and slot exchange. On timeout the game cancels the request, releases
any room membership and reports a connection failure. If a host cancels before
learning the new room ID, the client closes the room when that reply arrives.

The joining client waits for a slot from each earlier lobby member, including
the host. Both its own connectivity mask and the host's must match the occupied
slots. This keeps two matching partial rosters from opening the room early.
Peers exchange their slots as soon as both the link and their own assignment
are ready, in either order. Later arrivals can therefore finish joining even
while an earlier guest is still waiting for the rest of the roster.

Only the joining side selects a pair's route. `CPeerSetupPacket` carries the room,
setup token and attempt number inside the server's existing forwarding envelope.
UDP login starts after the accepting side acknowledges retiring the previous
attempt. UDP identities carry the same token and attempt number, so delayed replies
cannot finish another attempt. Connections remain tentative until the connection
test and route agreement complete. This fixes the historical asymmetric fallback
race where one client used direct transport while the other used relay.

### Recovery during a match

An established direct connection gets **one direct retry**, bounded at 15 seconds,
then switches to a tested relay if that retry fails. The retry reuses the registered
socket and a validated endpoint, without another registration round. Either
endpoint can request recovery; the original initiator remains the route-selection
authority. Relay is no longer permanent: a recovered direct path can be selected
again, with relay continuing to carry commands during a background handshake.

### Path health and route selection

Each pair probes both paths every two seconds. Direct probes are fixed-size UDP
challenges on the retained peer socket, outside the reliable ordered game stream.
They carry room/session IDs, a cookie exchanged through the authenticated lobby,
and a nonce checked against outstanding probes. Unknown, duplicate and expired
responses cannot produce RTT samples. The receiver limits responses and queue size.
Relay probes travel client-server-other-client-server-client through the existing
lobby forwarding envelope. They measure the entire relay path, not server ping.
The lobby transport is reliable, so its late/missing probe results describe
end-to-end deadline misses rather than raw network packet-loss percentage.

Session heartbeats still run every second. A blocked game queue alone no longer
means direct UDP has failed. Silence must persist for at least **15 seconds** on
both session traffic and the independent direct checks before recovery starts;
the measured RTT/jitter can extend this floor. Explicit transport closure also
starts recovery. Detection plus the one direct retry can therefore take roughly
30 seconds for a silent failure, followed by relay confirmation. These timers
measure wall-clock time, not simulation segments.

Quality decisions use smoothed RTT, jitter and missed probe deadlines, with at
least five replies and fresh measurements from both clients. Relay must beat the
direct score by 25% plus 100 ms; returning to direct requires a 10% plus 25 ms
advantage. An advantage must persist for 10 seconds, and quality changes have a
30-second cooldown. The score includes jitter and deadline misses, so it is not
identical to the displayed room ping. A command stream without acknowledgement
progress for 30 seconds can also justify testing a healthy alternative, subject
to the hold/cooldown. Tiny probes succeeding does not prove command delivery works.

Usable transports stay available during quality evaluation and route agreement.
The initiator selects; the other client confirms or rejects an unavailable route.
Both connections are drained during the overlap. A standby relay is tested when
direct connects, and independent probes continue after fallback. Quality-based
changes therefore avoid rebuilding a working direct connection. Actual direct
failure still uses the one-retry rule above. If Clumsy impairs both paths similarly,
the extra server hop will usually make relay less attractive. Internet routing can
still make an indirect route faster; fewer hops alone is not a latency guarantee.

Every ordinary game message is snapshotted, numbered and retained until a
cumulative application acknowledgement arrives. Sequence numbers survive route
changes. Recovery queues outgoing messages when no usable route remains, resends
the unacknowledged suffix on the selected route, and delivers incoming messages
in sequence exactly once.
Duplicate messages and acknowledgements from the old route cannot repeat commands.
Recovery does not emit another `CNewGameClient` or reset player slots. The existing
reliable UDP transport still handles ordinary packet retransmission on each route.

The lobby must remain reachable for relay to help. During an established match,
an unresponsive lobby leaves messages queued and the game's existing lag/departure
policy in control; a network timeout alone does not invent a player departure.
Departure, recovery-of-command-history, kick and outcome messages retain their
existing persistent server paths. Server-ordered removal drains received session
messages before publishing departure, including while a route switch is pending.
Simulation timing and replay command semantics are unchanged.

### Room ping and installation

Room ping follows the currently selected connection in both directions. The tooltip
appends **Direct UDP**, **Server relay**, or **Connecting** to the existing ping text.
It queries this client's route to that slot, rather than another player's metadata.
A relayed ping includes the server detour; a direct ping does not. The ping remains
an application RTT including frame processing, queues and retransmission.

Use the updated build on every client: the new peer setup and session packets
require matching clients. The existing server executable can forward these opaque
payloads without modification. On Windows the updated UI and protocol are in
`GameX.dll` and `Client.dll`. The packet-loss improvements below additionally
require the updated `Net.dll` and `Server_Client_Common.dll` on clients.

For a live test, first check that a normal room shows Direct UDP. Block only peer
UDP while leaving the lobby reachable: joining should try direct twice for
15 seconds each and then show Server relay. During a match, interrupt a direct pair and check for one
retry followed by relay, resumed command delivery, and no extra player/slot event.
Remove the impairment and check for a measured return to Direct UDP. With shared
500 ms delay and 10% loss, a responsive, faster direct path should stay selected.
Also test a three-player room with mixed routes and a departure during recovery.
Logs identify each endpoint attempt, recovery request and final selected route.

Automated regression coverage uses real local UDP for registration, peer login,
identity, connection testing and ping, with lobby introduction/forwarding modeled.
It exercises local/public selection, two blocked joining attempts, one-sided
setup, successful mid-match direct retry, blocked retry with relay recovery,
recovery requested by the accepting peer, and returning from relay to direct.
Real-socket tests also apply 500 ms delay with 10% datagram loss, pause the reliable
stream for 20 seconds, and deliver new commands while a direct retry is pending.
Path tests cover cookies/nonces, clock wrap, 15-second silence, independent probes,
shared delay/loss, hysteresis and coordinated switching. Session tests cover
retained messages, cumulative acknowledgements, stale session rejection, duplicates, ordering and
mixed direct/relay routing. Existing departure and room-start tests remain relevant.
Internet NAT traversal and live tooltip appearance require live game checks.

Direct UDP removes the server detour but does not select an optimized Internet
route. The existing 50 ms per-peer send spacing remains, and the unfocused game
adds a 40 ms sleep per main loop in [Game/main.cpp](../Versions/Temporary/Engine/Sources/Game/main.cpp).
These can contribute to same-PC RTT. The original 200-300 ms measurement alone
cannot establish which component caused the delay.

### Collecting a Direct UDP trace

Normal builds exclude the trace. An existing `direct-udp.log` cannot enable it.
For a private playtest, configure CMake with `-DBK2_DIRECT_UDP_TRACE=ON` and
rebuild the `Client` target. CMake remembers the setting in that build directory.
Before sharing a normal build, set `-DBK2_DIRECT_UDP_TRACE=OFF` and rebuild
`Client`. Replacing the diagnostic client stops logging and leaves past logs intact.

On the diagnostic build, connecting to the online lobby creates `direct-udp.log`
beside each player's game executable. Hosting or joining a Custom Missions room
adds a line before the first peer handshake. If the executable directory is
read-only, look beside the `Profiles` directory in the game's user data folder.
On Windows this is under `%LOCALAPPDATA%\OpenBK2` by default.

Collect both files after a join that shows Server relay and, if possible, a
Direct UDP join with the same opponent. The log appends across joins and restarts.
The files contain public and local IP addresses and ports. Share them privately.

Match the `setup=` and `attempt=` values across the two logs. On the joining
client, `attempt ended` identifies the outstanding handshake step. For a UDP
login timeout, compare its `TX LOGIN` endpoint with the other player's
`RX LOGIN`, then follow `TX ACCEPTED` and `RX ACCEPTED` in the reverse
direction. The times are UTC.

## Packet-loss mitigation (2026-11-24)

The reliable UDP transport now requests an acknowledgement within **25 ms** of
receiving data. It can piggyback the ACK sooner; otherwise it sends a small
ACK-only datagram even when the outgoing data window is full. ACK-only packets do
not occupy that window or trigger ACK loops. The deadline is serviced by the
network worker, so scheduling delays can extend it. The 50 ms data-send spacing
and one-second idle keepalive remain.

The RTT estimator starts at 333 ms and immediately adopts its first measurement.
Its retransmission timeout uses smoothed RTT plus four times the measured RTT
variation and a 25 ms ACK allowance, with a 100 ms floor. Repeated timeouts back
off exponentially, up to the existing 20-second transport limit. Three distinct
newer packet acknowledgements can identify a gap sooner, after a reordering
allowance of at least 25 ms or 1.125 times smoothed RTT. A timer still recovers
loss when no later packets arrive. These timers govern retransmission; they do
not change the 15-second direct connection attempts or route-health policy.

Updated online direct peers also negotiate a small redundant stream bundle.
An outgoing datagram can contain a new/retried block and one older unacknowledged
block, each up to 255 bytes. An idle sender can send the older block alone at its
next paced opportunity. Each block gets at most **one proactive extra copy**,
in a separate datagram, before falling back to ordinary retransmission. Already
acknowledged blocks need no copy. Both blocks count against the congestion window;
new or retried data takes priority when only one block fits. The largest bundle
is **534 bytes of UDP payload**, including protocol headers.

ACKs identify the actual stream offsets carried by each datagram. An ACK for an
original block cannot accidentally acknowledge unrelated data bundled with its
copy. The receiver assembles offsets in order and discards duplicate bytes before
application messages are delivered. The existing ring buffers, command segments,
deterministic simulation and replay format remain unchanged. This is redundancy
plus retransmission, not forward error correction; correlated loss can discard
both copies, and extra traffic can hurt a saturated connection.

`CPeerSetupPacket::Identity` advertises transport version 1. The initiator enables
bundle reception before advertising support, and transmission starts only after
the other peer advertises it. Missing support defaults to the legacy format.
Lobby connections, server relay legs and the separate LAN setup retain their
legacy wire format. The ACK/retransmission improvements apply locally on those
links, but direct bundle redundancy requires two updated online peers. An
unchanged server keeps its existing outbound ACK/retransmission behavior and
needs no deployment for this client update.

Transport regression tests cover a full send window, ACK loops, first RTT sample,
selective loss detection, timeout backoff, lost tail data, truncated bundles,
mixed capability versions, late original ACKs, bundled retransmission, 16-bit
packet-number wrap and 100 KB messages under loss/reordering/duplication.

A synthetic driver experiment sends 200 ordered 32-byte messages at 100 ms
intervals with deterministic 10% datagram loss in each direction and occasional
80 ms jitter. Both modes use the new ACK policy; only redundancy changes.
All messages arrived exactly once, byte for byte and in order. A local Windows
Release run measured the following application delivery delays (not room RTT):

| One-way delay / loss pattern | Redundancy | Median | 95th percentile | UDP payload bytes, both directions |
| --- | --- | ---: | ---: | ---: |
| 20 ms / isolated | Off | 35 ms | 310 ms | 15,116 |
| 20 ms / isolated | On | 40 ms | 145 ms | 24,002 |
| 500 ms / isolated | Off | 1,350 ms | 3,155 ms | 9,650 |
| 500 ms / isolated | On | 1,175 ms | 2,195 ms | 11,502 |
| 20 ms / three-packet bursts | Off | 20 ms | 1,005 ms | 13,493 |
| 20 ms / three-packet bursts | On | 70 ms | 860 ms | 20,782 |

These fixed traces show faster recovery of delayed commands at a bandwidth cost,
not a guarantee that every connection or percentile improves. Test live Clumsy
runs on both updated clients using the same delay, loss, map and command workload.

## Baseline design before the direct-only experiment

The following describes the baseline relay-capable design and its timing. The
current implementation above supersedes its fallback, setup and transport timing.

In an online custom match, the standalone `Server` introduces the players. Each pair first tries to connect directly over UDP and can fall back to a relay through that server. If Alice hosts a three-player game, Bob can send an order straight to Carol even when his connection to Alice uses the relay. All three machines run the simulation. At normal speed, even an order that arrives immediately takes **600 ms of simulation time from packing to execution**. The room's ping measures a different interval. [Peer connection setup][setup] · [Game packet routing][fanout] · [Simulation timing][ticks]

## From joining a room to issuing an order

1. **Join.** Clients log in and create or join a room on the configured server (UDP port `4200` by default). On a successful join, `CGameLobby` sends the newcomer the IDs of the existing members. The newcomer starts one connection attempt per member. The server exchanges observed IP addresses and ports, and the two clients try a peer login and identity exchange. A test packet on the selected connection produces the game's new-client notification. [Connection settings][settings] · [Member list][members] · [Address exchange][addresses] · [Connection tests][connections]
2. **Start.** The room host broadcasts the final slot roster and assignments. Each client maps network client IDs to simulation slots and loads the map locally. The transceiver broadcasts `ET_LOADED` and waits for the participating peers before advancing. The online host also closes the room to joins and maintains the server heartbeat. [Start packet][start] · [Loading barrier][loaded] · [Online host duties][host]
3. **Play.** Each client collects local orders. On every pack boundary it broadcasts a `CAISegmentFinishedPacket` with the absolute segment number, serialized commands, checksum and reinforcement checkpoint data. An empty command list still reports progress. Each receiver files commands under the issuing player's slot. All peers, including the issuer, execute them in slot order and in list order within a slot, and record the execution segment for replay. Unit positions and movement are computed locally. [Order submission][orders] · [Pack construction][pack] · [Receive path][receive] · [Execution and history][execute]

| Traffic | Route |
| --- | --- |
| Ordinary commands, loaded notices, room pings | `SendGamePacket` uses the selected connection for each recipient. A direct pair uses `CSimpleConnection`. A relayed pair wraps the payload in `CThroughServerGamePacket` on the lobby connection. The server swaps the addressing fields and forwards it. A broadcast with *N* human players has *N - 1* remote deliveries per sender. [Fan-out][fanout] · [Per-peer senders][connections] · [Relay handler][relay] |
| Chat | Online lobby chat uses the server. Room chat uses the game connections. In-match chat sends to each eligible player, filtered by team for team-only messages. [Lobby and room chat][chat] · [In-match chat][match-chat] |
| Departure, recovery and outcome | Online `BroadcastGameControlPacket` explicitly sends a `CDirectPacketToClient` envelope through the persistent lobby connection. For example, a leaving client resends its final command packs and announces its cutoff there before tearing down its game connections. Server traffic during a direct match is therefore expected. [Control route][control] · [Final commands before leave][leave] |

**LAN** uses UDP discovery on port `4201`. The host advertises the room and accepts joins. The LAN driver distributes peer addresses, and `CLANClient::SendGamePacket` sends directly to each listed recipient. From there LAN uses the same transceiver, timing and receipt barrier as online play. [LAN room setup][lan-room] · [Peer introduction][lan-peers] · [LAN send path][lan]

Both modes use the engine's reliable, ordered byte stream over IPv4 UDP. One application packet can span multiple datagrams, and several small messages can share a datagram. The driver acknowledges datagrams, resends unacknowledged stream blocks and holds later bytes until a gap closes. On a relayed connection this happens independently on each leg. [UDP socket][socket] · [Stream framing and retransmission][write-stream] · [Ordered receive][stream]

## What the room ping and command delay measure

**Room ping** is the application round-trip time (RTT) to the player whose slot you are viewing. About every five seconds the client sends a timestamped `CPingPacket` over the game connections. The recipient echoes it to the sender, which subtracts the original timestamp using its own absolute clock. This includes transport queues, both clients' packet processing and, for a relayed pair, two passes through the server. The LAN browser measures discovery request/reply time to the host separately. The transport also estimates RTT from acknowledgements on each physical connection. [Room timer][room-ping] · [Echo and display value][echo] · [LAN discovery RTT][discovery] · [Transport RTT][acks]

**Order delay** follows the simulation clock. The game sets a segment to 200 ms. Multiplayer starts with `nLatency = 2` and `nSegmentsPackSize = 1`. For an order packed at segment 100, the current code does the following. [Game clock][clock] · [Multiplayer settings][ticks] · [Command indexing][receive]

| Segment | What happens on an uninterrupted 1x game clock |
| --- | --- |
| 100 | The sender packs the order and reserves command slot 101. Receivers put the order in the same slot. |
| 102 | The ordinary receipt barrier requires packet 100 from each participating peer. A missing packet pauses progress here. |
| 103 | The executor consumes command slot 101. The order runs on the issuer and the other clients at this simulation boundary. |

The formula is **execution segment = packet segment + pack size + latency**. An order queued between boundaries also waits for the next pack, giving roughly **600 to 800 ms from queuing to execution** at 1x with regular frames and timely delivery. Network transit overlaps this interval. A late required packet or a slow client can extend wall-clock time for everyone. The existing departure test illustrates the same rule with packet 14667 and a command recorded at 14670. [Receipt barrier][barrier] · [Timing formula][formula] · [Departure test][drop-test]

## Where latency can be reduced

**1. Help more pairs connect directly.** The initiating client opens a per-peer socket but sends its registration on the persistent lobby connection. The server advertises the source address and port it saw on that registration. On both sides, `SendBreakThroughPacket` opens yet another socket on an OS-selected port. A router performing network address translation (NAT) can therefore open a mapping for a different port from the one that needs to receive the game traffic. Test registering and probing from the **same bound socket used for the peer connection**. Compare direct-connection success with players behind separate routers and keep relay fallback. For pairs that need the relay, server operators can choose a location with a low combined RTT to both players. [Initiator registration][registration] · [Server observation][relay] · [Probe socket][probe-socket] · [UDP mappings and filtering][nat]

**2. Forward relayed packets sooner.** The server drains incoming packets and sends replies on a **50 ms** loop. A packet arriving just after a drain can wait nearly one period on each relay traversal, longer under load. A relayed ping passes that point twice. Wake the forwarding loop on queued traffic while keeping lobby and database maintenance on their own schedules. Preserve ordering between forwarded commands and departure notices. This change targets relayed pairs. [Server loop][server-loop] · [Receive and send order][server-pump]

**3. Reduce queues during bursts and loss.** Normal updates to one transport peer are spaced by at least **50 ms** and carry at most **255 bytes of stream data** each, about 5 KB/s per direction before retransmissions. An idle sender with an open congestion window can send promptly. Acknowledgements (ACKs) usually ride outgoing packets, with an idle send after one second. A quiet receiver can therefore leave a sender waiting for an ACK. Benchmark shorter send spacing and a bounded delay for pending ACKs under asymmetric traffic. Keep congestion control and track the cost in datagrams per second. [Send gate][pacing] · [Stream block limit][block] · [ACK and retransmit timing][acks] · [UDP pacing guidance][udp]

**4. Shorten order delay when ping is already low.** Prototype executing packet 100's commands at its existing receipt barrier (102). This would save **one 200 ms tick at 1x** while retaining the current delivery deadline. Every peer must agree on the rule. Check replay dispatch, checksums and the last command accepted before a player drops, all of which depend on execution boundaries. Simply setting `nLatency` to 1 makes `nLatency / 2` zero, which the pack-boundary check uses as a modulo divisor. `MaxLatency` sizes history buffers. Lag and disconnect timeouts govern how long to wait for missing peers. [Pack sizing][ticks] · [Receipt barrier][barrier] · [Pack-boundary check][pack-check] · [Drop calculations][formula]

## How to tell which change helped

1. **Identify the route per pair.** During room setup, the server can log `clients ... are connected through the server` when console logging is enabled. A relay subscription can also be requested when a direct connection closes. To confirm steady-state routing, record the selected connection type per pair or inspect the endpoints of sustained gameplay traffic. Lobby heartbeats alone give no route information for orders. [Server relay logging][route-log] · [Direct connection teardown][teardown]
2. **Measure three intervals separately.** Compare room echo RTT, time queued before transport send, and local order enqueue-to-execution time. Use a monotonic clock on the same machine for each interval. Record the segment and missing-player mask when the simulation waits. The existing `last_match_packets.txt` correlates sent and received packs by segment and sender. Its event rows contain no wall-clock timestamp, so RTT needs a separate measurement. [Match trace format][trace]
3. **Compare like with like.** Use the same map, speed and commands on direct LAN, direct online and relayed online connections. Include a three-player mixed-route match and a run with loss or jitter. Compare median and 95th-percentile RTT, time spent stalled, command response, retransmissions and datagrams per second. Check that peers and replay agree on command segments and checksums after a player leaves. [Transport regression tests][net-tests] · [Departure regression tests][drop-test]

The timing figures above are derived from source at `10fc837cd`. Local Windows Release tests passed for ordered transport under loss/reordering, connection removal, graceful leave and replay command timing. Internet RTT, NAT traversal success rates and the proposed improvements still require measurements on live player connections.

[settings]: ../OBK2_Examples/MultiplayerConnectionSettings/README.md
[members]: ../Versions/Temporary/Engine/Sources/Server/GameLobby.cpp#L272
[addresses]: ../Versions/Temporary/Engine/Sources/Server/GameLobby.cpp#L331
[setup]: ../Versions/Temporary/Engine/Sources/Client/PlayGameProcessor.cpp#L81
[connections]: ../Versions/Temporary/Engine/Sources/Client/ConnectionInternal.cpp#L112
[fanout]: ../Versions/Temporary/Engine/Sources/Client/PlayGameProcessor.cpp#L384
[start]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerMode.cpp#L316
[loaded]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L1148
[host]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeNivalNet.cpp#L213
[orders]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L158
[pack]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L533
[receive]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L980
[execute]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L419
[relay]: ../Versions/Temporary/Engine/Sources/Server/ControlLobby.cpp#L272
[chat]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeNivalNetChat.cpp#L21
[match-chat]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeMessages.cpp#L403
[control]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeNivalNet.cpp#L339
[leave]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeMessages.cpp#L289
[lan-room]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModeLAN.cpp#L374
[lan-peers]: ../Versions/Temporary/Engine/Sources/Net/NetPeer2Peer.cpp#L523
[lan]: ../Versions/Temporary/Engine/Sources/Client/LANClient.cpp#L84
[socket]: ../Versions/Temporary/Engine/Sources/Net/LinksManager.cpp#L84
[write-stream]: ../Versions/Temporary/Engine/Sources/Net/NetStream.cpp#L27
[room-ping]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerMode.cpp#L31
[echo]: ../Versions/Temporary/Engine/Sources/GameX/MPManagerModePackets.cpp#L652
[discovery]: ../Versions/Temporary/Engine/Sources/Net/NetServerInfo.cpp#L89
[clock]: ../Versions/Temporary/Engine/Sources/GameX/Initialization.cpp#L82
[ticks]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L143
[barrier]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L291
[formula]: ../Versions/Temporary/Engine/Sources/GameX/MPPlayerDrop.h#L18
[drop-test]: ../Versions/Temporary/Engine/Sources/GameX/test/MPGracefulLeave.cpp#L543
[registration]: ../Versions/Temporary/Engine/Sources/Client/ConnectionEffortInternal.cpp#L149
[probe-socket]: ../Versions/Temporary/Engine/Sources/Client/ConnectionEffort.cpp#L11
[nat]: https://www.rfc-editor.org/rfc/rfc4787.html#section-4.1
[server-loop]: ../Versions/Temporary/Engine/Sources/Server/main.cpp#L149
[server-pump]: ../Versions/Temporary/Engine/Sources/Server/Server.cpp#L277
[pacing]: ../Versions/Temporary/Engine/Sources/Net/NetA4.cpp#L938
[block]: ../Versions/Temporary/Engine/Sources/Net/NetStream.h#L98
[stream]: ../Versions/Temporary/Engine/Sources/Net/NetStream.cpp#L133
[acks]: ../Versions/Temporary/Engine/Sources/Net/NetAcks.cpp#L80
[udp]: https://www.rfc-editor.org/rfc/rfc8085.html#section-3.1.6
[pack-check]: ../Versions/Temporary/Engine/Sources/GameX/MPTransceiver.cpp#L486
[route-log]: ../Versions/Temporary/Engine/Sources/Server/GameLobby.cpp#L676
[teardown]: ../Versions/Temporary/Engine/Sources/Client/PlayGameProcessor.cpp#L193
[trace]: ../Versions/Temporary/Engine/Sources/GameX/MPPacketTraceLog.cpp#L198
[net-tests]: ../Versions/Temporary/Engine/Sources/Net/test/NetTransport.cpp#L296
