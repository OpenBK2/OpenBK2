
# AGENT LEARNINGS

- I initially checked the Lua stack immediately after `Script::DoString` and
  missed the queued script thread. In a standalone mission test, call
  `ExecuteThreads()` and check results through a registered callback.
  `GetUnitRPGStats` returns -1 for the model ID, and squad and mechanical
  class numbers overlap. Check the first result before filtering by class.

- For Custom Missions, the lobby admits members before the host assigns slots.
  Exercise both orders of peer connection and local slot assignment. Matching
  connectivity masks alone can describe the same incomplete roster.

- Weather has two different end times. `CWeather::IsActive()` includes fade-out
  for flight restrictions, while `IsModifierActive()` ends when fade-out starts.
  Check reinforcements against units already on the map during both fades.

- When copying a unit or flagstaff reference into a generated map, resolve the
  href relative to the reinforcement or party XDB first. Write the game-root
  path with its original xpointer so moving the reference preserves its target.

- Testing the peer trace with a pre-created log missed what players saw on a
  fresh install. Run the diagnostic DLL in separate host and join processes
  with no trace file beside either executable. TestClient's `enter_lobby custom`,
  `create_game` and `connect_game` commands exercise the server lobby path.
  Repeat with the normal build and a pre-existing log as well. A previous
  playtest must never turn address logging back on.

- Exercise departure with the final sequenced frame still in the shared accepting
  driver. A fixture that starts at the individual connection queue skips the
  ordering race with the lobby. During a route change, test each direction of
  the connection test independently and delay the lobby confirmation past the
  attempt deadline. The accepting peer may already have sent its first room
  update while the joining peer still needs to retry.

- The stream block wire format is a four-byte offset, a one-byte length and
  that many payload bytes. Write those fields individually. GCC 13's
  `-Warray-bounds=2` flagged the packed-struct copy in the redundant send path.

- When adding redundant stream blocks, track the offsets carried by each physical
  datagram. Aliasing an old packet number to a newer bundle can let a late ACK
  commit unrelated, undelivered bytes. Retire mappings on packet-number reuse,
  validate the whole bundle before processing its ACKs, and test lost bundles,
  late originals and counter wrap. ACK-only packets must bypass the data window
  without requesting more ACKs. Measure redundancy against the same ACK policy:
  lower tail latency can cost bandwidth and worsen median latency.

- Mistake: a heartbeat on the reliable ordered game stream treated head-of-line
  blocking as a dead UDP path. Probe reachability on the retained socket outside
  that stream, measure relay end to end, and require sustained quality evidence
  before changing routes. Keep the usable route while testing its replacement.
  Also inspect nested timeouts: the old UDP login backoff stopped after roughly
  six seconds despite a longer client attempt deadline. Continue login within
  the same bounded attempt rather than silently shortening the user's timeout.

- Reliable UDP alone cannot preserve a message stream across a route switch.
  Retain serialized application messages until cumulative acknowledgement,
  keep session sequence numbers across retries, and deduplicate received data.
  Give route selection one authority, fence delayed identities by attempt,
  and do not publish another room client during recovery. Test real sockets,
  one-sided failure, an accepting peer's recovery request, and server-ordered
  departure while route confirmation is pending.

- Mistake: isolated direct-connection tests did not establish that online room
  joining worked. Same-PC clients received their router's public endpoints;
  TRY_SHORTCUT is post-login and cannot fix a failed public-address login.
  Exchange bound local endpoints before login and test the complete UDP
  handshake with an unanswered public endpoint, including the public retry.
  Report failed joins as CConnectGameFailed and leave the server room;
  CGameClientRemoved has no slot to remove while the join UI is still waiting.
  CNodeAddressSet::GetAddress also needs a Windows DLL export when Client calls it.

- Online peer setup must register and punch from the retained peer socket.
  The server's registration reply goes to the persistent lobby ID even when
  registration arrives on the probe connection, so no server protocol change
  is needed. Disabling game relay fallback must cover both effort types;
  departure subscriptions and explicit control envelopes are separate paths.
  Drain setup state events without requiring an incoming packet, and replay
  early accepting-net packets when the successful connection is installed.

- One terrain patch is 16 x 16 fog tiles, so 8 x 8 base summary blocks give a
  2 x 2 upper grid on the smallest map. Fog hierarchy counters must track real
  zero/nonzero visibility transitions, not observer counts. Rebuild derived
  summaries from applied fog and script masks on load before queued updates run;
  script masks have twice the resolution and their own legacy overlap semantics.

- The Exact Shot binary round-trip test loaded a sparse XML resource into an
  editor-created record with schema-sized arrays. Binary loading replaced those
  arrays without updating bindings, so database cleanup indexed stale elements
  and fast-failed on both Windows Debug architectures. Use a detached CObj for
  binary deserialization targets that do not need a database identity. Create
  SAIGameConsts through NObjectFactory: its virtual methods are not exported
  for direct construction by a Windows test executable.

- Reload HUD durations already use `GetRelaxTime()` and its stored random factor,
  but the client animates a snapshot. Modifier changes need an RPG notification
  for the owner and any mounted building; testing `GetReloadInfo()` alone misses
  stale client data. Exercise queued updates through the RPG transformer.
- Headless reload-notification tests initially crashed because direct ammo queries
  need less setup than client updates. Mounted notifications need the AI map,
  visible fog and the updater's suspended grid; unit RPG transforms also need
  the CAILogic singleton even when no scenario tracker is installed.

- `IsBursting()` includes the animation's action-point wait. For reload HUD
  suppression, check actual shooting with shots and ammunition remaining.
  Final shots already notify RPG changes, but interrupted bursts need a refresh
  too, or a suppressed cooldown can remain hidden after firing stops.

- Gun collections contain a `CBasicGun` per shell type, while `SCommonGunInfo`
  represents the physical gun and its shared last-shot time. Group HUD cooldowns
  by the latter and retain the fired shell for its randomized reload duration.
  Animate client timestamps with the game clock so pause and speed apply.
- A factory-created database record without a DBID will not survive a CDBPtr
  save/load round trip. Use a real database fixture for resource serialization,
  or retain the original background as an external object when testing only a
  UI decorator's saved state. Check the simulation RNG, not the visual RNG.

- `CAIUnit::UpdateEnableAblitiy` publishes auto-use as false. Apply an ability's
  auto-use default after that update through its activation event, so the executor,
  stat modifier and final UI state agree. Keep defaults in ability initialization,
  not the executor's recurring segment, so manual toggles and saved choices persist.

- Editor property descriptors were cached by schema field address across database
  reopen. Reused addresses could classify resource links as structs, losing undo
  snapshots or builder dependencies. Clear that cache before loading an editor
  schema, not during static teardown. Windows x86 Debug reproduced this with
  shuffled VisObjBuilder tests (seed 98255) when normal-order runs passed.
- Check reinforcement links after each delete/undo, not only after a final clear;
  otherwise the final assertion cannot locate the operation that lost the data.

- AreaDamageSystem selects unit splash only; static objects retain their separate
  resolver. ResistanceBased infantry uses Area2 directly, while Legacy first
  tries Area then its standing-only Area2 fallback. Falloff distance uses the
  nearest point of the same compressed/cracked combat rectangle as intersection.
- Mistake: a tank splash RNG test counted only cover, armor and damage. Virtual
  TakeDamage also rolls track breakage, even with probability zero. Inspect the
  concrete target's damage override before asserting a resolver's RNG count.

- Unit placement updates are suspended in fog. Movement audio needs its own
  client position at visibility refreshes; calling mechanical AIUpdatePlacement
  just for sound can also update tracks and particles. Keep firing/impact effects
  outside movement gain, and omit zero-gain engines from shared 2D mixes.
- A new header method can precede an existing elaborated `struct` declaration.
  Declare the referenced type at namespace scope before the first use; the later
  declaration does not make earlier method signatures self-contained.

- Visible-terrain distance uses cell boundaries in AI coordinates, not fog-cell
  centers. Normal fog cells span 64 coordinates, but single-player script reveals
  can expose individual 32-coordinate tiles. Keep the observing party explicit,
  preserve the unit-visible shortcut, and ignore camouflage detection coverage.
- Windows test preludes can expose the `max` macro even when the library uses
  `NOMINMAX`. Parenthesize `(std::numeric_limits<T>::max)()` in those tests.

- Per-unit camouflage detection uses `SpyDiscoveryRange` in meters, while the
  global limit uses visibility tiles. Both CAIUnit and CSoldier supply fog info.
  Keep the applied close radius separate from a pending override, including
  in saves, so updating or removing an observer subtracts its actual counters.
  Nonzero schema defaults need `preserveDefault` to survive missing binary chunks.
- Mistake: directly constructing `SMechUnitRPGStats` in a Windows test required
  unexported virtual methods and dependent sound factories. Create these records
  through the database factory and serialize through `AddPolymorphicBase`, as
  existing database-backed fixtures do; ownership alone does not ensure exports.
- Headless fog tests that transfer observers to party 0 can reach the updater's
  uninitialized presentation grid. Save/restore the updater and give it a neutral
  observer in the fixture; keep this test-only setup out of simulation code.

- Camouflage detection uses `GlobalWarFog.cpp`'s `AI.WarFog.CamouflageOpenRadius`
  in visibility tiles, capped by each registered observer's maximum sight.
  A visibility tile is 64 AI coordinates. This setting is outside `AIConsts.cpp`
  and its `AIPropertyConsts` schema. Radius overlays are distance limits, since
  terrain and sight sectors still filter individual tiles. New scene marker
  kinds require resizing the serialized marker vector when older saves load.
- Mistake: fog fixtures pass `CGlobalWarFog::Init` a maximum in AI tiles,
  while its getters and registered sight use visibility tiles (half as many).
  Convert explicitly; an accidentally tiny maximum can enter legacy tracer
  paths that do not support one-tile rays and corrupt later tests.

- Alt+R is `show_areas_down/up` (shooting areas); `show_ranges_down/up` is Alt+Z
  (artillery ranging). Both the 3D Alt+R overlay and minimap call the unit's
  virtual `GetShootAreas`, so a transport override can include its towed gun
  without changing selection or simulation state. Area centers are absolute.

- Generic bone mutators use bone-local units, including hierarchy scale.
  The old 3_7_inch_AAG recoil of 1.2 moved only 0.0920422 because Basis has
  scale 0.0767018. SetBoneRecoil now normalizes the muzzle's world-space -Z
  direction and converts the requested world distance into the recoil bone's
  frame. Its mesh Y can differ from the barrel axis. Verify both bone and
  composite-transformed vertex movement. Normalize the body-shake axis too:
  the muzzle locator's scale previously amplified its configured angle.
- SHMatrix::HomogeneousInverse returns false even after computing a valid
  inverse. Use Invert when checking invertibility. fastgltf quaternion
  constructors are explicit and need floating-point literals for every
  component; integer zeros cause narrowing errors in their variadic template.

- Bunker mounted-gun collections use the building slot as their common-gun
  index, leaving empty entries before it. Each slot still owns only one ammo
  pool shared by all shell types. Report the first actual gun's pool once per
  slot, including later armed slots; iterating GetNCommonGuns repeats ammo.
  Mounted weapons are owned by soldiers, who may survive building destruction
  during evacuation. Check the mount before advancing any firing phase.

- Mistake (2026-11-07): printing a full CI log flooded and truncated the tool output.
  Search large log attachments for errors and failed targets first, then read only
  the relevant context. Check file size before attempting a complete log read.

## Cooperative strategic AI

- Diplomacy parties are team IDs 0/1/2, not map player slots. Strategic fog and
  enemy queries use the party; reinforcement pools and COOP unit ownership use
  the bot's actual player ID. Multiple bots also need separate threat contributions
  instead of mutating one shared unit's previous position/weight.
- `det_map` preserves insertion order, not sorted-key order. Normalize General
  owner order on load and use stable unit IDs or saved task ordinals for ties.
  Never inspect a `remove_if` tail to find removed tasks: it contains moved values.
- Missing primitive BinSaver chunks can overwrite an initialized fallback with
  zero. Guard optional nonzero defaults with `HasChunk`. Rebuild saved iterators
  after their containers load, using a stable key, and include their progress in
  checksums. Hash logical fields instead of legacy struct padding.
- Retain worker registration until the old task has discarded transferred units.
  Clearing it immediately permits duplicate assignment on an A-to-B-to-A transfer
  within one tick. Formation handoff must wait until every soldier has changed
  owner; towed guns retain their truck's effective ownership during the transition.
- A Windows compile rejected `IsValid(const CCommonUnit*)` because the legacy
  helper casts to non-const object bases. Use explicit null and `IsRefValid()`
  checks. Verify geometry constructors before calling vectors uninitialized:
  `CVec2` already initializes its coordinates to zero.
- Discover header paths with `rg --files` before adding includes. A guessed
  `3DLib/Point.h` did not exist; `CVec2` lives in `Misc/Geom.h`. Use `rg -g` for
  filename patterns instead of passing wildcard paths to Windows `rg`.

- A successful workspace build does not refresh the configured CMake install.
  A new map flag was tested against old installed GameX, AILogic and Stats DLLs
  even though its schema was updated. Compare deployed binary hashes, then
  install matching runtime dependencies and schema before reporting an installed
  fix. Use scoped install scripts to avoid replacing custom mission data.
- CPtr keeps the allocation after the last owning CObj is released, but the
  engine reconstructs an invalid default object there. After MP EndGame,
  IsGameEnded on that retained transceiver may be false again. Result UI must
  account for invalidation as well as the committed inactive mission state.

- Game localization text files are UTF-16LE with a BOM: `NText::LoadUnicodeText`
  rejects UTF-8, including the UTF-8 text in older authoring examples. Validate
  new text archives through the game's VFS/database and NText reader. Preserve
  prefix/suffix spaces and omit resource-text final newlines, which are displayed.

This file is meant for AI agents only, both for read and write purposes.

- Mistake: equating the Fire Rockets ability with TRAJECTORY_ROCKET broke mod
  launchers. MOD18 H-39 uses GRENADE; Type 4, Nebelwerfer, GMC and BM-13 use
  HOWITZER for damage, while GMC/BM-13 smoke uses ROCKET. Inspect the actual
  installed mod records before choosing a filter. Preserve native artillery
  aiming, installation and projectile paths; extend only the missing multi-gun
  vehicle salvo. Match the selected launcher's projectile, trajectory and damage
  type, and let each gun finish its own aim/burst in stable gun order.
- Tests that only assert IsFiring can pass with wrong projectile types and no
  functioning shots. Initialize guns through the real factory, advance the
  simulation clock, and verify ammo consumption and moving ballistic shells.
- Entrenched tanks already reject movement through `CanMoveCritical`, but the
  mech attack state used to queue an explicit trench exit after range rejection.
  Fix the order transition as well as firing constraints. A test cannot create
  an active tank path after setting its entrenched flag: `SendAlongPath` rejects it.

- Priority-zero weapons need the vehicle to stop; they are not necessarily matching
  barrels. The installed Marder III H lists its hull MG before its turret Pak 40,
  both at priority zero. Grouping all such weapons in CMechUnitGuns::Init and the
  CTankShootEstimator constructor makes the cannon depend on the MG's penetration.
  Match weapon records and shell indices in both places, preserving separate
  common-ammo identities. Serialized estimator fixtures bypass constructor masks;
  cover real initialization as well as selection and attack-state firing.
- Headless attack fixtures select a missing gun in one Segment and fire in the next.
  Register constructed guns as external fixture objects before reading state pointers,
  or the reader creates copies and pointer comparisons do not inspect the live gun.

- A thread-local converter can be destroyed before static console-log cleanup.
  Writing an invalid handle into its own destructor does not make later member
  calls valid; GCC can remove that store. Keep a trivially destructible lifetime
  flag outside the cached object, and use a scoped converter after destruction.
  Test actual process exit in a subprocess: assertions can all pass before the
  final log flush segfaults.

- Deterministic test inputs need explicit sequencing too. Two `seq.Next()` or
  `seq.Uniform()` calls in one argument list ran right-to-left on MSVC/GCC and
  left-to-right on Clang, changing only the double atan2/pow test hashes.
  Generate each argument in its own statement, preserving the recorded input
  order; do not change golden hashes or the math library to hide the mismatch.

- Do not validate UTF-8 by round-tripping through wchar_t. Linux iconv can
  preserve values above U+10FFFF that Windows rejects. Validate shortest UTF-8
  encodings and Unicode scalar ranges explicitly, with boundary tests for
  surrogates, supplementary characters, truncation and legacy 5/6-byte forms.

- Resolve app_name.txt from the installation root before selecting either user
  folder. Keep portable name validation shared across platforms, including
  Windows device names, and append the variant beneath an explicit user-data
  override too. Test with explicit roots rather than the user's real AppData.

- `ResolveDataPathCase` takes a base directory ending in a separator and a
  relative path, and returns only the relative portion. For absolute settings
  paths, split `root_path()` from `relative_path()` and restore the root after
  resolving. Passing an absolute path with an empty base searches the CWD on
  Linux; Windows hides the mistake because its case resolver is a no-op.
- For standalone WSL checks, stage cached headers in native temporary storage;
  searching many Boost include directories through `/mnt/c` is very slow.
  Use `-iquote` for local System headers: `-I` on the case-insensitive Windows
  mount lets `System/Time.h` shadow the standard `<time.h>` header.

- Physical Editor settings and database IDs under Data/Editor are different
  namespaces. Redirect physical files, not VFS IDs, and keep szStartFolder as
  the installation root for game resources. Audit direct CFileStream/ifstream
  consumers as well as the shared XML helpers. Module menus are assembled in
  CWxMainFrame::AddMenuResources, where shared File actions can be added once.

- Editor startup errors should use NMessage::Error with an explicit title before
  user data is loaded. Including port/messagebox.h introduces an SDL dependency
  that MapEditor does not declare. The Linux Clang CI job skips the editor, so
  passing it does not validate changes to editor code.

- Per-user profiles must be initialized before startup.cfg, including in the editor.
  Nested exec calls need a saved include context and storage class; the old handler
  prepended `..` and could reload installation defaults after profiles moved.
- Known Folder declarations are hidden by this tree's XP-era SDK target macros.
  Keep modern Windows API adapters in a small translation unit without the legacy
  PCH. Standalone tests that include Windows headers also need NOMINMAX before
  Boost UUID headers; otherwise min/max macros produce misleading template errors.
- Secret Service lookup attributes are public metadata. Store the username inside
  the protected payload, and check locked items when deleting: password_clear only
  removes unlocked entries. Keyring calls belong off the login UI thread.

- `CMilitaryCar::Segment` updates the ability state, then guns, then turrets. An idle gun can therefore request a turret return after Binoculars has aimed it. Suppress the return at execution time for the turret held by the active ability, rather than clearing the request only during aiming. Check cancellation and loaded states as well as unrelated turrets.

- Mechanical Binoculars use `ACTION_COMMAND_USE_SPYGLASS`; `ACTION_COMMAND_USE_BINOCULAR` is a separate legacy command. A turret's `TurnHor` does not enforce its horizontal constraint, so aim states must clamp it and use hull assistance when appropriate. For towed guns use `CArtillery::TurnToDir` to preserve packing before rotation, and leave turret control to installation actions while they run. Serialized artillery fixtures use chunks 4/5 for guns/turrets, unlike military cars' 3/4; factory-only checks cannot verify actual aiming.

- Stationary autonomous attacks need filtering during gun/target selection, not only after the winning target is chosen. `CanShootToUnit` permits movement; use `CanShootToUnitWOMove` for range and firing feasibility. Revalidate cached targets and active attacks after visibility or Hold Fire changes. Persist the stationary marker in both the command (including its copy constructor) and attack state so queue insertion and save/load cannot restore pursuit behavior.

- Additional fog sectors must share the unit's visibility mask. Store the maximum covered radius in `nOldRadius` so moving, shrinking, deleting, or transferring a unit removes every old contribution exactly once. Turret angles come from simulation-time interpolation, so stationary units with platform sights need periodic fog updates too. Platform zero is the hull; platform N maps to turret N - 1, using `GetPlatform` for constructor remapping.
- `OBJECT_NOCOPY_METHODS` constructs a default instance during factory creation and cleanup. Helper objects using it need a valid default constructor; non-owning references cannot supply that state. Resource destructors are protected, so regression fixtures should own generated resources with `CObj` instead of putting them on the stack.

- UI text fitting: glyph advances and padded line cells are not visible letter bounds. PT Sans's initial `J` can extend left of its origin. Try the smallest translation that fits the visible letters before removing runtime font enlargement, and use that same corrected origin when drawing placed captions. Correct horizontal overhang per line before combining paragraph bounds; different lines can overhang opposite edges. Keep intentional scroll viewport clipping out of font fitting. Round wrapping constraints inward and autosized bounds outward when converting between screen pixels and virtual coordinates.
- Font regressions should use the actual control, style, parent clip, and shipped font. Encyclopedia names occur in both the body-font list and the centered heading; testing only the heading misses list failures. Include 800x600, the 1024x768 reference size, widescreen and ultrawide sizes, and 4K.
- Broader glyph tests can use the six runtime sizing code pages from `NCodePages`. Check `CFace::HasGlyph` so replacement glyphs do not masquerade as coverage of unsupported characters, and exclude raw markup delimiters from plain-text samples. UI bound checks and independent bitmap coverage tests complement each other.
- `<val ...>` styles resolve through GameX's `CInterfaceState::GetMLTag` and
  `UIConsts.Tags`. The HP outline uses a fallback only when that tag is absent;
  mod-defined tags take precedence. Append it after the caption's DB formatting.
- Windows builds here use Visual Studio's `Launch-VsDevShell.ps1` and bundled CMake. If sandboxed Ninja stalls before compilation, stop only the processes started for that build and retry through the approval tool. The bundled formatter is under `VC/Tools/Llvm/x64/bin`; pass it to the hygiene wrapper with `CLANG_FORMAT`.
- The `python` and `py -3` commands can resolve to inaccessible Microsoft Store executables. For hygiene scripts, use the working interpreter recorded as `_Python3_EXECUTABLE` in the configured build's `CMakeCache.txt`.
- Fail fast when loading the Visual Studio environment: use `$ErrorActionPreference = 'Stop'` and, if scripts are disabled, a process-scoped execution-policy bypass before `Launch-VsDevShell.ps1`. Otherwise PowerShell can continue into CMake without SDK library paths and report unrelated missing libraries such as `ole32.lib`. In Windows PowerShell, restore `Continue` before redirecting native build output and check `$LASTEXITCODE`; otherwise a CMake warning on stderr can terminate an otherwise valid build.
- A Windows `LNK1140` can come from accumulated linker PDB state rather than current source size. In October 2026, `AILogic.pdb` had grown to 6.34 GB; regenerating it produced a 178 MB PDB. Treat that cleanup as recovery, not proof that the underlying cause is fixed. Repeated single-object links reproduced growth with `/INCREMENTAL`, even with `/PDBTMCACHE:NO`; `/INCREMENTAL:NO` stayed stable. The Release presets use RelWithDebInfo, which inherits incremental linking from CMake unless explicitly overridden. Switching the flag does not compact an existing PDB, so old oversized files need one regeneration. Keep `/debug` for crash symbols. VS Code's later `Failed to prepare executable target ... undefined` message was secondary to this link failure.

- Automatic exit from existing entrenchment must use `ACTION_MOVE_LEAVE_SELF_ENTRENCH`, including the formation factory whitelist. Casualties rebuild a squad's public command mask and can remove its dig-in ability while survivors remain dug in. Requeueing movement ahead of a rejected public ability command creates an infinite queue retry. Test the real `Segment`, preserved movement order, and completion in a live mission.
- A partial binary fixture resets omitted primitive fields to zero. Mistake: assigning unique IDs before loading merged the formation and soldier command queues. Assign distinct IDs after loading or serialize them explicitly. Internal action IDs are above 1000 and must never index a public command bitmask. Inspect the concrete state type when it has no `GetName` override.
- Legacy Lua `Sleep` takes 50 ms ticks while simulation advances in 200 ms segments. Truncating values 1 through 3 to zero prevents yielding; asynchronous waits need a minimum of one segment. Mission fixture scripts require `return 0;` instead of bare `return;`, and live console traces require `game_writelog=1` (written to `console.txt`).
- Death/removal callbacks do not necessarily remove an already-dead or stale member. Consume stale container entries or traverse a bounded snapshot, preserve normal death callbacks, and protect units whose ownership changed. Dead soldiers normally retain their owner backlinks for corpse processing; clearing those indiscriminately changes unrelated behavior.

## Bulk sed over a name used by two layers

Mistake: replacing `theGroupLogic.GenerateGroupNumber()` with the simulation variant across
AILogic with one `sed` also rewrote `CAILogic::GenerateGroupNumber`, which is the client's
path to the same function, and a commented-out line. Caught only by reading the diff.

Avoid it: when a function is called from both the client and the simulation, list the call
sites with `grep -n` first and edit them by line, or anchor the pattern to the caller's
context. Read `git diff` of every touched file before building.

## Replays: which build and which player

- A replay records the build id that made it (`szImageId`). Find the branch that build came
  from before trusting a crash or a divergence: a command class missing from the current
  checkout loads as null.
- `--replay=` defaults to player 0. Use `--replay-player=N` or the console command
  `replay "<name>" <player>` for another viewpoint.
- `--setvar=name=value` is unambiguous; current builds also accept `--setvar name=value`.

## Replay disconnects and time labels

- The multiplayer results screen formats `IScenarioTracker::ESK_TIME`, which is
  elapsed real-time seconds. Keep hours, minutes and seconds in one zero-padded
  format string; the old concatenation omitted the colon after hours.
- A report of `s 3895` can mean elapsed seconds, not the command segment. Read the
  replay's checksum times and segment duration before choosing a dump time. This
  multiplayer recording used 200 ms segments, so its 3894-second disconnect was
  applied at common segment 19470.
- Player removal is simulation input: it stops and transfers units and clears the
  scenario's presence flag. Record the removal at its applied simulation boundary,
  before that segment's orders. A synchronized network drop by itself is not a
  replay command. `last_match_packets.txt` can establish a missing event's exact
  tick; do not infer it from checksums or silently alter historical recordings.
- Use isolated profiles and binaries for replay verification. Manual interaction,
  including pausing, invalidates an unattended baseline; restart it before drawing
  conclusions. Keep the original recording and all its checksum samples when
  testing a recovered copy.

## Intermittent replay divergence and original-build diagnostics

- Repeat each baseline before attributing a difference to the selected replay
  player. The same original executable and recording can alternate between the
  matching and diverging result; one run per viewpoint is not a controlled result.
- Inspect the original build's argument parser. In build 3ac99c1, quoting a simple
  flag such as `--replay-verify` leaves the quotes in the parsed token and silently
  disables the flag. Pass simple flags bare and confirm the verification banner.
  That build also needs the console `replay "name" player` form for its viewpoint.
  Launch with the isolated `bin` directory as the working directory: its startup
  configuration paths are relative to `../Profiles`, not to the executable path.
- RNG history record indices and the actual generator draw counter are separate
  counters. Match call sites and actual draw counts before interpreting offsets.
- Enlarging a history vector can change allocation layout and hide memory bugs.
  Preserve the original allocation when adding diagnostics, or attach a debugger
  to a normally launched isolated process shortly before the event. A debugger
  attached at startup can itself change heap behavior.
- Light simulation checksums cover visible unit state and shells, but not every
  AI state, scheduling deadline or RNG state. Equal checksums do not establish
  equal hidden simulation state immediately before a divergence.

## Repair targets and cached typed pointers

- Trains and artillery are not `CTank` subclasses. The repair-state ASYNC came
  from reading `IsTrackDamaged()` through an invalid cast of an artillery target.
  Use the actual runtime type for class-specific state, and clear the cached
  tank pointer whenever a new non-tank target is selected.
- Serialized caches can preserve a valid pointer to the wrong previous target.
  Refresh derived target pointers before use as well as on target selection.
  In regression fixtures, inspect the saved cache as a common base pointer;
  loading it as `CPtr<CTank>` can hide an invalid train cache by casting it to null.

## Simulation waits and regression fixtures

- This Lua VM cannot suspend a native predicate by sleeping and returning.
  Preserve its function, arguments and caller PC until a later simulation segment;
  handle CALL, TAILCALL and a native StartThread entry separately. Synchronous
  callbacks must report an error when the condition still requires waiting.
  Existing stack, PC and sleep serialization can preserve the pending call.
- Exercise error reporting in Release too. Lua source metadata is omitted there,
  but stack formatting still needs an initialized source pointer.
- In DLL-backed factory tests, an inline null cast can be optimized away and fail
  to load the registering library. Use an actual exported symbol as the link
  anchor. Inspect each inheritance level's serializer before populating fixture
  fields; an infantry formation pointer belongs inside its soldier base record.
- PowerShell does not expand Bash brace or wildcard path operands for `rg`.
  Search a directory with `-g` filters or pass explicit paths instead.

## Editor resource paths and deletion

- A file picker can succeed while the property parser silently rejects its
  result. Check the complete picker-to-controller path, including Windows drive
  colons, and resolve game-relative sources against both the active mod and Data.
- Deleting MPConsts reinforcement links exercised a scalar array undo path that
  appended an empty child name and cast reference metadata to a struct. Preserve
  the element value itself; test non-empty links, repeated removal and undo, and
  clearing the whole array through the real property grid.
- Editor-only database references must own their identity, not borrow raw target
  manipulators. A deleted target can outlive its browser row in another open
  property view. Include renaming, missing targets and saved deletions in tests.
- Pending deletions must suppress on-disk rediscovery until Save or Discard.
  Repeated deletion must be idempotent so recreating a name cannot leave a second
  queued file removal that deletes the replacement.
- For a Windows gtest that catches an access violation without a useful stack,
  run with GTEST_CATCH_EXCEPTIONS=0 to let TestCrashTrace report the fault location.
- Release-only GUI test validation missed wxWidgets' Debug CRT `new` rewrite.
  With module-local mimalloc overrides, that allocates on the CRT heap and frees
  through mimalloc during wxEntryCleanup. Define `__NO_VC_CRTDBG__` in the wx
  allocator hook, and reproduce allocator changes in CI's Debug configuration.
- GUI fixtures must keep narrow argv storage alive through wxEntryCleanup and
  report wx assertions to gtest across startup and teardown. A modal assertion
  dialog otherwise hides the original failure behind a CI timeout.

## Towing approach and attachment order

- A nearby stopped truck must let the artillery pack and rotate toward it before
  aiming for the authored tow point, which may be across the gun or a map border.
  Use a one-sided stopping distance so a simulation step cannot skip a narrow band.
- Hook proximity during a turn does not establish completed attachment geometry.
  Verify the precision path's final position and facing before accepting it; otherwise
  overlapping units can repeatedly turn, stop early, and restart without translating.
- In serialized fixtures, preserve target-position chunks when changing a state's
  phase: missing vector chunks can reset the target and trigger movement interruption.
  Serialize SAIAngle as its nested integer record, and derive geometry from the engine's
  direction vectors rather than assuming heading zero points along the X axis.
- For unattended Windows mission runs, use an isolated profile/data overlay and
  `--setvar=force_app_always_active=1` so losing window focus cannot stall the script.

## Replay command clock ordering

- Multiplayer applies commands before advancing the segment timer. The replay
  transceiver advanced it first, so CAILogic::UnitCommand refreshed curTime one
  tick ahead and contaminated subsequent group commands in that segment.
  In MatchFrom_2026-10-25_20-05-50, marker 8371 preceded camouflage; two fresh
  viewpoints first disagreed with the recording at 1685000 ms. Removing only
  that marker, or suppressing only UnitCommand's clock write in a diagnostic
  DLL copy, independently restored all 1686 checksum/RNG samples through 28:06.
  The clock-only diagnostic then matched all 4200 samples in the original build.
  Fix the dispatch ordering, preserving suspended timer advancement, rather
  than changing group allocation or dropping recorded markers.
- Light replay checksums omit ability deadlines and scheduling state. The first
  checksum mismatch can be later than the command that introduces the error.
  Verify the exact original DLLs and preserve original recordings and checksums
  when constructing a targeted diagnostic copy.
- Do not treat that old recording as a validation oracle for a newer branch's
  changed simulation. Prove the cause using the original build, then validate
  the source fix with focused timer/dispatch tests against the current branch.

## Artillery crew visibility

- Serving soldiers retain their cached visibility and rely on artillery to update
  it. Attaching a previously hidden crew to an already-visible gun needs an explicit
  visibility sync for every party, plus the normal client notification, even if the
  gun's visibility did not change. Recalculate after ownership changes so the new
  owner sees its crew immediately.
- For terrain that stays visible, compare the party's tile counts with the applied
  masks of individual observers. A crewman can leave sight at the capture site
  even when the abandoned gun and its original crew have all stopped spotting.
  Check the crewman's sight both when the serving state takes effect and when it ends.
- The infantry factory creates `CInfantry`, a subclass of `CSoldier`. Serialized
  fixtures need both base-class chunks before the `CAIUnit` visibility fields.
- A Windows DLL-only relink can leave the test directory's copied DLL stale when
  the import library does not change. Check the copy's hash or timestamp and refresh
  it before judging a regression test against the new implementation.

## Multiplayer base warnings

- Base-circle threats emit `EFB_KEYBUILDING_ATTACKED` in `CBuildingSimple::Segment`,
  before friendly defenders can cancel capture progress. Recipient filtering belongs
  only around the local feedback call; it must not gate enemy detection or capture state.

## Autonomous aircraft targeting

- The legacy light-AA estimator can select an aircraft without any current firing
  solution. Zero-setup artillery uses the general mech attack state, which can pursue
  it. Restrict both acquisition and the saved automatic attack state to prevent a
  plane leaving range from restarting pursuit; explicit orders need their own path.
- When testing DLL-backed command queues, check exports for every new out-of-line
  call, including existing accessors such as GetCurCmd. Missing one surfaces only at
  the final Windows link after a large header rebuild.

- gtest here is a DLL on Windows but its `GTEST_LINKED_AS_SHARED_LIBRARY` is install-interface only, so tests compile without dllimport: functions link, data (`GTEST_FLAG_SET`) does not. `add_unit_test` now defines it. Never put it on the gtest target, because gtest_main defines `main` with `GTEST_API_`.
- A benchmark or test that includes `3Dmotor/stdafx.h` gets `windows.h` without NOMINMAX; it only compiles beside `<limits>::max()` because glm's `_fixes.hpp` happens to undefine the macros. Do not read "the neighbouring benchmark compiles" as proof.
- A test that never linked has never run. When fixing a link failure, run it under CI's configuration: `NormalTransform_test` took 17 s on Clang, 137 s on RelWithDebInfo and 727 s on Windows Debug, past ctest's 600 s. Time heavy tests in the Debug tree before pushing, and check every workflow on the commit, not only the linked job.
- `static_cast<int>` of NaN or infinity is undefined, and clang really does differ from `cvttss2si` (0x80 and 0xff against 0). When SSE and scalar kernels agree with each other but not with a live baseline, on one compiler only, look for undefined behaviour in the baseline.
- Mistake (2026-11-04): ran `python -I - <<'EOF'` with an empty heredoc ahead of a `python -c` edit, and the shell hung on the REPL it started. The memory note already forbade bare `python -`. Pattern to avoid: any `python -` at all, even as a no-op. Better: put the edit in a script file in the scratchpad and run `python -I script.py`, or use `python -I -c` alone.
- A tool that replays something the model editor did must load the editor's configs (`startup.cfg`, `editor.cfg`, `autoexec.cfg`), not the game's. `game.cfg` sets `camera_near_plane = 40`, so editor icon shots taken from closer than 40 (jeeps, motorcycles, small guns) rendered empty, and it ends with `main_menu`. Check `camera_near_plane`/`camera_far_plane` first when a render comes back blank.
- Mistake (2026-11-05): ran a bare `python -` again, as a leftover no-op in a chained command, and it hung until stopped. Never chain `python -` into anything; use `python -I -c` or a script file.
- `.gitignore` carries the macOS `Icon?` pattern, and this clone matches case-insensitively, so a new `scripts/icons/` folder is silently ignored and never shows in `git status`. Run `git check-ignore -v` on a new folder whose files do not appear as untracked.
- Zip entry names without flag bit 11 are CP437 by the format, and older mod paks use it (MOD-18: `Sturmm\x94rser`). `CZipFile` now converts them to UTF-8 when it reads the directory; before that, `u8path` in `NVFS::PreprocessPath` threw and ended the process. A new Windows executable that writes files named from game data needs `Game/utf8.manifest` in its sources, or narrow Win32 calls use the ANSI code page and produce mojibake paths.

## Editor icon exports

- Hardware UI quads already use bilinear filtering, but their atlas has only one
  mip level. Large icon reductions need separate mipmapped textures, not just a
  sampler-state change. Generate alpha-weighted mips at load time so existing paks
  benefit too; the outline compositor needs its own filtered CPU sampling.

- Mistake (2026-11-05): exported high-resolution icons with their pixel dimensions
  in Texture Width/Height. The 42x42 UI then sampled a transparent corner, although
  archive loading and image roundtrip tests passed. Keep the logical UI footprint
  separate from DDS dimensions and verify actual UI drawing, including outlines.
  The software texture iterator also assumed power-of-two dimensions; test 42x42,
  rectangular non-power-of-two images, and one-pixel dimensions as well as 512x512.

- `CArray2D` is indexed `[y][x]`. The legacy square icon crop hid swapped axes;
  exercise non-square source and output sizes when changing image dimensions.
- `CStringManager::SplitFileName` returns backslashes even on Linux. Normalize
  its directory result before joining a physical output path.
- Icon camera fields are editor-only metadata, available through `IObjMan`.
  A private `IGameView` and camera can render units without replacing the open
  editor scene; lock manual scrolling on that camera as well as auto positioning.
- A new test linking MapEditorLib needed an explicit `gr2` dependency for its
  Windows runtime copy. The `granny::granny` interface dependency did not put
  `granny2_x64.dll` beside that executable; inspect DLL imports on 0xc0000135.
- Archive exports need the editor binding serializer to retain hidden camera
  metadata without saving unrelated edits. Package the texture dimensions and
  unit references as well as DDS pixels, and test them through the game VFS.
- `wxZipOutputStream` marks non-ASCII names as UTF-8 when given `wxConvUTF8`;
  `wxZipEntry::SetFlags` is protected. Store UTC wall-clock entry timestamps to
  match the VFS's comparison with loose files.
- A headless test must not call `Is3DActive` to anchor the renderer DLL: it
  dereferences the graphics device. `GetFrameTransitionCapture2` returns the
  static target holder without requiring a device. Tests linking mech stats
  also need the FFmpeg runtime PATH and a UTF-8 manifest for non-ASCII fixtures.
- On Windows, `std::filesystem::rename` can reject replacement of a mounted
  archive even with delete sharing. `ReplaceFileW` succeeds while existing
  mapped readers retain the old bytes; use it as the atomic writer's fallback
  and test replacement with both old and new archive mounts alive.
- IconRender and editor batch exports now share `SceneB2/UnitIconRendering`.
  Keep camera corrections in `scripts/iconrender/icon_overrides.txt`; CMake embeds
  that file for both callers. The editor supplies its saved lighting/grid and
  reads live camera metadata, while the CLI reads the hidden fields from XML.
- Camera regression fixtures must call `IsPropertyModified` before changing a
  value to enable its lazy baseline capture. Checking only after the edit reports
  false even when the unsaved value is correctly retained.
- Files embedded at CMake configure time must be included in every build job's
  sparse checkout, including tests and benchmarks. SceneB2's shared icon overrides
  live under scripts/iconrender, outside the engine source tree; a full local
  checkout hid the missing CI dependency on Windows and Linux.
- Linux CI promotes enum-mixing warnings to errors. Use EPixelFormat constants
  when selecting between pixel formats, since SPixel4444::ID and SPixel8888::ID
  belong to separate anonymous enums. Use wxSizerFlags for combined layout and
  border settings instead of bitwise operations across wxWidgets enum types.
- Running IconRender from the Windows build tree needs `gr2` in its link closure
  and the FFmpeg `bin` directory on PATH for codec DLL dependencies. An exit code
  of 0xc0000135 before any output is a loader failure, not an empty icon render.
- Mistake: the private icon view omitted Scene::AddObject's model precache and
  treated WaitForLoad(true) as a blocking load. It only sets a flag for Draw;
  geometry can finish loading after first-frame bounds were evaluated. Precache
  the model and call LoadEverything before RenderTarget advances the DG frame.
  A few isolated renders missed this: full 512x512 batches failed on different
  valid units across cold runs, while the corrected batches rendered all 396
  model-backed records in the installed 403-unit data set.

- Mech weapon selection uses `CTankShootEstimator::ChooseGun`. Its infantry MG
  preference sets shots and bursts to zero, subtracting one relax time from the
  score. Check actual weapon records before blaming that branch: BK2E-GBC's DT,
  Besa and Browning vehicle MGs are tagged WEAPON_HEAVY_CANNON. The ordinary
  estimator also charges an entire burst even when its first shot can kill;
  the common vehicle flamethrower's two-shot burst scores 4 seconds before travel
  and turning. Identify flames by shell trajectory, not weapon category.
- Legacy SWARM scans call `LookForTarget`, which immediately returns for a live
  current enemy. Updating only the scan's cached best gun cannot fix weapon
  choice. Flame-equipped units now explicitly reevaluate that enemy at the scan
  cadence between bursts. Release only the previous gun during a switch;
  `CMechAttackUnitState::StopFire` stops every weapon. Secondary free fire cannot
  move the hull controlled by the active gun, so the close-range flame preference
  does not close the gap after an MG engages outside flame range.
- Headless firing fixtures need more than selection fixtures: initialize the
  owner's path/collision state and animation controller, the fog grid used by
  MG point ratings, and a current command for empty-ammo reselection. Free
  soldiers need wMaxAngle = 65535, and spatial visibility needs nVisIndexInUnits
  as well as visible4Party. Missing these produced fixture crashes and false
  firing rejections; exercise the real secondary-fire scan to catch them.
- Autonomous artillery targeting in `CAIUnit::LookForTargetInRange` substitutes
  noticeable crewmen for a manned gun and omits the gun itself. Explicit mech
  attacks initially evaluate the actual ordered target instead. In BK2E-GBC,
  Churchill MKVII Late's Besa has range 20, a 0.78-second single-burst score and
  HEAVY_CANNON classification, versus range 35 and 2-second aim for its 75 mm.
  Ordinary travel-plus-kill scoring can therefore favor an MG approach to a
  crewman even with a usable cannon shot. While moving, secondary free fire
  excludes priority-zero guns unless firing in movement is enabled. Artillery
  and serving-crew targets now prefer usable shots over approaches, and SWARM
  reevaluates these engagements between bursts at its existing scan cadence.
  `GetArtilleryIfCrew` identifies serving crew without new DB fields.
- Mistake: partially reloading an attack-state test fixture cleared omitted
  scalar fields, including its SWARM flag and enemy party. Initialize movement
  phase and permissions in the same load as the other attack fields. Exercise
  a real unfinished path and assert both stopping and firing after reselection;
  checking only the selected gun missed the malformed fixture.

## Host migration and recorded removal ownership

- Compare packet-level applied removal segments before investigating combat UB.
  In the 2026-11-09 match, backend removal reached the replacement host before
  the departing host's leave packet. Local promotion caused rejection of that
  in-flight packet: Musikant removed slot 0 at 7782, other survivors at 7781.
  Recovered replay copies differing only in that tick reproduced both exact
  checksum and RNG states. Host handoff needs a converged boundary before it
  executes; taking the minimum after simulation passes it cannot repair history.
- Command history retains CPtr, not CObj. A local CObj in PlayerRemoved invalidates
  its recorded CDropPlayerCommand on scope exit, reconstructing it with player -1.
  The replay then misreports the invalid object as an unknown command type. Test
  the real recording ownership lifecycle, not only raw-new insertion into history.
- Preserve original replay bytes and checksum samples when recovering invalid
  removal records from packet logs. Label diagnostic copies and record changed
  validity bytes, player fields, segment keys, and hashes. Build-ID disagreement
  must remain visible even when full checksum/RNG reproduction succeeds.
- Apply queued removals in slot order at command dispatch, after the manager
  drains packets. Applying inside a packet handler makes simultaneous transfers
  depend on arrival order. Remember applied cutoffs and stop on an earlier
  correction after execution; this simulation has no rollback.
- A packet P's commands execute at P + pack size + latency. Releasing a leaver's
  ordinary receipt barrier must still require the command prefix before removal.
  Keep a separate timeout for missing input from an already disconnected peer.
- Host authority can change twice before a correction arrives. Preserve the
  retiring host's correction authority for already-known departures, and defer
  a future host's authenticated self-departure until its preceding handoff.
  Exercise actual manager packet handling and recorded removal order, as well
  as the portable scheduling policy.

## Reliable transport and timeout voting

- A retransmission alias can outlive its ACK record after immediate send failure
  or a timer jump that expires the record before the retry creates the alias.
  Retire the old alias at every packet-ID reuse, including empty transmissions.
  Test a complete 16-bit cycle and preserve valid delayed-ACK retry chains.
- A bounded ring is not a message-size limit when messages can stream through
  it. Both outgoing enqueue and incoming frame assembly must make incremental
  progress. Exercise the former boundary, multiple large frames, a missing
  leading fragment, reordered/duplicated packets, and malformed length headers.
  Allocate according to received data rather than an untrusted advertised size.
- Timeout votes represent current observations. Match current eligible voters,
  scrub departed voters, renew continued waits, and withdraw or expire approvals
  after recovery. Different peers can observe recovery at different times;
  test two actual managers and delivery of a newly generated retry.
- CMake's copied runtime DLL can remain stale when only the DLL implementation
  changes and a dependent test does not relink. Verify test-local DLL hashes
  against built modules before accepting results after network-library changes.
- Manual MP pause returns from DoSegments before refreshing lag reports, while
  packet handling and timeout voting continue. Received command data can leave
  a stale manager lag mask that two paused observers use to kick a recovered
  peer. Test accepted receipt packets and fresh votes through actual handlers;
  suppressing simulation must not suppress required-input status refresh.
- The original explicit remote pause packet changed only metadata. Its UI waited
  for the separate five-second missing-input threshold, and owner/observer
  allowances remained different after resume. Distinguish simulation gating,
  pause notification, and budget ownership when diagnosing a late pause screen.
- Keep raw receipt waits separate from explicit pause reasons, and charge their
  union once. Settle and rebase the active interval before applying a received
  remaining-budget snapshot. Publish the owner's charged allowance on resume;
  observers' later-starting clocks cannot reconcile themselves to it otherwise.
- Verify recovered input after draining the entire packet batch and before kick
  consensus. A queued vote can precede the recovery packet in that same batch.
  Test both the no-kick case and a genuinely missing peer that still times out;
  excluding every voter alone can conceal stale observation bugs.
- Merging departure recovery into COOP needs both the script-outcome boundary
  check and PruneRecoveryCommands in AdvanceToNextSegment. Union the Windows
  test runtime PATH lists so neither COOP nor departure tests lose FFmpeg DLLs.
  The incoming CMPHeadlessAI fixture also needs the branch's GetDetectionAreas
  override; a textually clean merge can still leave new test doubles abstract.

## Pathfinding fallback bounds

- A clamped path start can become invalid again when CalculatePath substitutes
  lastKnownGoodTile for a blocked start. Unit initialization seeds that cache from
  placement without a bounds check. Validate the fallback against CAIMap before
  adopting it; a passable neighbor does not make the current tile safe to index.
  The November 14 dumps all read mapBuf[640][243] at the same instruction.
- Terrain fixtures must refresh SmoothLock after adding static obstacles before
  asserting CanUnitGo. Omitting that refresh left the fixture's start passable
  and bypassed the failing fallback branch. Propagate helper assertion failures
  so a malformed fixture cannot continue into misleading path assertions.
- On a bunker approach I assumed the tank would reach the static path's final
  tile. CStandartPath2 uses the penultimate waypoint. Check the destination on
  the unit's active movement path and whether the gun can fire from there.
- Test helpers can gain different meanings for the same positional bool on each
  branch. In AggressiveAttacker, preserve entrenchment and command origin as
  independent inputs, and adapt incoming ReadFields calls to InspectFields.

## Cooperative merge regression coverage

- Editor-managed arrays retain per-element reflection values alongside the C++
  vector. Resize them through IObjMan in fixtures; shrinking players directly
  left stale metadata and crashed MPCoopRules during teardown in Windows Debug.
  Assert the actual size too: SetValueArraySize used the removal count as the
  starting index, so shrinking six elements to one retained five instead.
- MSVC STL assertions can fast-fail without reaching the test signal handlers.
  A temporary debug CRT report hook can capture the stack before termination;
  it distinguished database cleanup from lobby validation in this failure.
- Scripted reinforcements notify strategic AI per unit and again for the whole
  batch. Worker deduplication alone does not deduplicate force balance. Track
  owned-unit balance registration in SP as well as COOP, and test removal and
  same-build save/load alongside repeated intake.
- Testing the reinforcement credit store directly misses the Lua entry point's
  game-mode guard. Exercise the real GiveReinforcementCalls callback with timed
  income both enabled and disabled, including removals and numeric boundaries.
- A multiplayer tracker switched to SINGLE still retains its mission's flag
  economy. Use a no-flag mission when testing explicit SP credit removal; a
  flag mission intentionally ignores that removal. Aggregate CPtr members need
  an explicit CObj.GetPtr() initializer on MSVC.
- A host's start packet can arrive before another peer's final slot update.
  Send the complete finalized roster and validate it before applying it.
  SMPSlot assignment deliberately omits client IDs: use copy construction and
  swap when adopting an authoritative roster, and test the serialized packet
  through the actual handler with stale local fields and shuffled slots.
- For replay viewer tests, leave map player zero vacant and put a scripted bot
  before the first recorded human. A COOP tracker reports the bot as present,
  while the recorded lobby roster identifies the humans who played.
- The game room's Minimap window is centered inside a frame that draws its
  foreground after its children. Attach preview overlays beside that frame and
  use the minimap's window rectangle for its actual origin. GetPlacement gives
  the alignment offset, which is zero on the horizontal axis in the stock skin.
- Clamping the full name label pushed short nicknames away from their flags.
  Keep the label width for wrapping and use the rendered glyph and outline
  bounds to decide how far the label needs to move at a minimap edge.
- Plane maneuver completion describes the formation's last advance. Test a new
  order on the tick the old maneuver ends. The command queue still holds the
  outgoing state while constructing idle flight, and its waypoint already
  includes the aircraft's group offset.
- Multiplayer packets use a sequential NetSaver. `HasChunk` cannot detect
  optional fields there, and short reads are zero-filled. For a required
  report, check a trailing nonzero format tag and test it with `CreateNetSaver`.
- A pending departure releases the ordinary packet wait before changing the
  simulation roster. Base lockstep votes on the applied roster and the packet
  prefix guaranteed to execute. Test a fast peer leaving while others still
  need its final packets, and compare their replay commands at the removal tick.
- A test that temporarily wrapped the database VFS in a local `CObj` left the
  next export with an invalid VFS when the last owning reference expired.
  Load temporary GLBs by absolute path through the already mounted VFS.

## Blender particle export

- Save the emitter's point-cache bake in the example .blend before checking
  byte-for-byte exports. An unbaked simulation gave slightly different positions
  when evaluated again after scrubbing, despite using the same emitter seed.
- Keep optional Geometry Nodes examples in a sibling collection outside the
  default effect. The exporter includes child collections, so a demonstration
  point grouped with the smoke became a visible sprite in the game.

## Armor and unit display fixtures

- An XML test unit that omits its six required regular armor entries can load
  with an empty vector. Supply all six when testing directional armor fallback.
- Stock armor labels use a fixed height. Set `ResizeOnTextSet` to false in
  layout fixtures. Its default of true collapsed an empty test panel before the
  labels were measured.
- The armor diagram uses label positions to identify facings. Testing that
  each label had a separate row let misplaced labels pass. Check each label's
  original vertical position and the gap between the roof and rear values.

## Trench terrain geometry

- Map-placed trenches can reach the renderer once per added part. Each update
  can cut the earlier sections again with a slightly different width or end
  normal. Reproduce terrain gaps with the ordered cuts. Applying only the final
  outline to a fresh tile missed both gaps on SummerTest.

## Editor terrain picking

- The editor height query writes the intersection with the extended border
  surface even when it returns false for an off-map hit. Preserve that XY for
  shape control points and clamp object picks per axis. When testing an angled
  ray, account for Vis2AI rounding each endpoint before the intersection.

## Tank weapon timing

- Testerino's IS-2 has zero vertical turret speed. Its rest angle is 49152 and
  its elevation limit is zero. Using the angle difference as milliseconds added
  16.384 seconds to the cannon estimate. Check `DoesRotateVert()` before
  computing elevation time and keep the normal travel and firing comparison.
- My first long-range fixture let the idle guard radius exclude the hull MG.
  Run the player attack state and check the MG still wins with the cannon
  forbidden. A new truck's armor entries default to 100 and 120, so zero both
  bounds on all six sides and run `PostLoad` for an unarmored target.

## Mechanical point commands

- I initially assumed the wrong axis for a point command test. Build offsets
  with `GetVectorByDirection` so they match the simulation's direction units.
- Loading just a replacement turret array in an artillery fixture reset its
  deployment fields. Include the installation state and crew operability when
  restoring the fixture.
- Mission button observers are prepended. Register a fallback shortcut before
  contextual commands so a visible and enabled contextual button gets first use.
- `SUnitActions.availCommands` uses the 128-bit command mask. Add editor labels
  and start command targeting to `NBitField::UnitCommands` in
  `MapEditorLib/BitFields.cpp`. Use the command ID for the bit and let
  `ReMapCommands` translate it to the separate user action ID.
- My test called `CTurret::GetHorCurAngle`, whose inline body calls an
  unexported helper on Windows. Check `IsHorFinished` and `GetHorFinalAngle`
  together when testing arrival from outside the DLL.
- Restoring even a partial `CAILogic` save calls `SConsts::Load` and recomputes
  derived settings such as the binoculars cone angle. Initialize these in the
  shared test setup so tests also work when run individually or shuffled.
- I duplicated a tunable hold time in two tests. When the default changed,
  both failed. Compare legacy loads with a fresh record and check the timing
  boundary one millisecond before the configured duration and at expiry.

## Unit movement

- During a partial artillery capture, `usedSoldiers` records the original
  infantry after the replacement crew already exists. To test interruptions,
  restore that capture state, issue the move through the command queue and
  advance two segments. Check membership after the first and the active
  move after the second.
- The soldier's speed modifier and the squad's cached speed can disagree.
  Check the formation after an active movement segment. My first partial
  load omitted field 26 and zeroed the speed divisor, so supply its normal
  value of 1 and verify the base speed before testing modifiers.
- With `adjust_group_speed` enabled, point orders sample forward speed
  before the first movement segment. Test that cap and the actual path
  speed after a straggler catches up. The formation's cached maximum
  alone misses both limits.
- `FirstSegment` sets the timestep used by `AdjustSpeed`. Sample the speed
  right after adjustment to test the ramp in isolation. `SecondSegment`
  replaces it with the path's reported speed or the distance travelled per
  millisecond, which can hide the effect of a local speed cap.
- Artillery can report an idle path between packing and the first move or
  turn. Check the command state before starting automatic deployment. My
  first headless fixture omitted the actions record and crew, which blocked
  the test from reaching deployment. Supply both and initialize the command
  queue and group logic to exercise the transition to rest.

## Infantry aiming in tank pits

- Self-dug foxholes set `IsInTankPit()` on soldiers. Check firing eligibility
  and burst turning separately. A soldier can turn without leaving the pit,
  while a vehicle still needs to aim within its turret or hull gun limits.
- My first fixture initialized the soldier animation before loading its stats.
  `CAnimUnitSoldier::Init` reads the attack poses immediately, so place the
  soldier first. In a mission test, wait for the squad to finish moving
  before setting the starting directions or the path will overwrite them.

## Vehicle rocking

- Mechanical units use move and stop notifications for rocking. A placement
  can still carry speed after a stop, and a vehicle can die before the next
  stop notification. Replay both cases with a late placement and check
  `NeedUpdate()` after advancing the unpaused segment timer. Live amphibians
  have a separate idle mode in water.
- My first temporary water test constructed a database record directly,
  which failed to link on Windows. The game can create it through
  `MakeObject` with its type ID. `NDb::CreateNewObject` is editor-only.

## WAV sample loops

- I initially read SDL_mixer duration -2 as unknown. It means infinite.
  Check for a WAV `smpl` loop when a clip decodes but the game computes
  zero milliseconds. A one-frame loop can produce constant output with
  nonzero RMS, so check the sample range after the first pass too.

## Counter-fire

- The database spells the ability `ABILITY_ANTIATRILLERY_FIRE`. Rocket
  artillery uses its own salvo state, while SPGs use the tank factory.
  An order issued by an executor still passes through the unit's command
  mask. Test with counter-fire as the only ability so suppressive fire
  cannot hide a missing command path.
- A short rocket salvo can end before the next executor tick. Check ammo
  use and the queue after that tick to catch duplicate orders.

## fastgltf builds

- An empty `simdjson.cpp` reproduced six unresolved symbols in the Windows
  x64 Debug build even though the object file appeared on the link line.
  fastgltf 0.9.0 checks only the downloaded header. Keep the two files in
  one verified archive and expose the header to the engine's glTF callbacks.

## Editor cliff heights

- The terrain generator orients both cliff types with downhill normals and
  jitters the face. Use the generated `precVerts` and `precHeights` for edits.
  The face samples four underlying vertices, and the ridge already contributes
  `addHeights` to the rendered surface.
- Protecting all four corners of every face sample left dips on the high side.
  For the selected cliff, subtract the bilinear ground rise from the relative
  point height and re-evaluate the ridge. Keep neighbouring faces protected.
- My terrain fixture linked with an unresolved cast for `NDb::SMaterial`.
  Include `3Dmotor/DBScene.h` where a test owns an `STerrainInfo` so its
  material pointers have a complete type at destruction.

## AI target scans

- Passing an enemy directly to the weapon estimator bypasses the map scan.
  My first scan test also left the battle position at zero, which counts as
  an assigned reserve. Use the normal (-1, -1) position, an empty cache
  and a computer player to exercise the artillery scan on a flame tank.
- On Windows a rebuilt AILogic DLL left the old copy beside the targeting
  test because the import library did not change. Check the DLL hashes and
  use the test target's LINK_DEPENDS to refresh its runtime copy.

## Mine clearing

- The truck checks for mines on a timer, but the build state checks for
  arrival every segment and finishes an idle truck's order immediately.
  Test arrival between scans. The crew's existing clear command already
  moves the formation to the destination before each engineer searches.

## Edit line scrolling

- I initially updated scrolling on Reposition alone. CWindow::SetPlacement
  only repositions children, so a direct width change could leave the caret
  outside the edit field. Exercise both resize paths and check the actual
  draw origin, clip and caret in screen pixels as well as the stored text.

## Online lobby and direct UDP

- I initially applied the lobby receive budget to every UDP driver. This
  broke the peer transport test that drains a large frame after a gap.
  Use the explicit online driver flag for lobby limits and rerun NetTransport
  and ClientConnectionRemoval, including the slow real-socket cases.
- A successful incremental OpenSSL install hid a Windows nmake issue.
  Exercise the ExternalProject in a separate build directory. Build the
  libraries and CLI explicitly before install_sw with implicit rules disabled.
- An incremental Windows build left older Net.dll and GameX.dll beside the
  executables when their import libraries stayed unchanged. Link dependencies
  on the runtime DLLs refresh the post-build copies. Check their hashes before
  testing a rebuilt Windows client against the Linux server.
- My targeted builds missed the standalone NetProbe link, and using a
  prebuilt TLS prefix missed FindPerl picking MSYS Perl. Keep the driver's
  sources and libraries together for all three consumers. Check a normal
  Release build with the original cache and a build without a TLS override.
