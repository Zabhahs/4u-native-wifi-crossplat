# MH4U/MH4G internet multiplayer: protocol stack and Pretendo server (researched 2026-12-28)

Local clone paths (for re-checking): /tmp/claude-0/s/111981778705/scratchpad/mh4u/src/{monster-hunter-4-ultimate, nex-protocols-common-go, nex-go, full/*, NintendoClients.wiki, 4u-native, mh4u-decomp}. Note: forum.pretendo.network and pretendo.network/progress returned HTTP 403 to fetches, so forum content below comes only from search-engine snippets (marked "snippet"). No live game server was contacted.

## Q1. NEX/Rendez-Vous basics (PRUDP, auth, access key, game server ID, NEX version)

### Takeaway
MH4U uses NEX (PRUDP over UDP, Kerberos ticket from an auth server, then a secure server). Pretendo's server uses access key `d44c6198`, PN-token game server ID `0011D701` for all regions, and emulates NEX 3.6.1.

### Cited Findings
- NEX is based on Quazal Rendez-Vous; on 3DS the game server location is requested from the NASC server (action LOGIN); each game server is an authentication server (ticket granting only) plus a secure server; 3DS packets are PRUDP V0 or V1 (varies per game) — [Kinnay wiki: NEX Overview](https://github.com/kinnay/NintendoClients/wiki/NEX-Overview-(Game-Servers))
- NASC is https://nasc.nintendowifi.net/ac, needs the ctr-common-1 client certificate; LOGIN sends gameid, titleid, gamever, PID + uidhmac, serial etc. and returns `locator` (game server host:port) and `token` — [Kinnay wiki: NASC Server](https://github.com/kinnay/NintendoClients/wiki/NASC-Server)
- On 3DS a game server account (username/password) is created with NintendoCreateAccount the first time you go online; Kerberos source key is derived from that password, never sent — [Kinnay wiki: Kerberos Authentication](https://github.com/kinnay/NintendoClients/wiki/Kerberos-Authentication)
- Pretendo MH4U server: access key "d44c6198", default library version 3.6.1, UseStructureHeader=true, MaxSilenceTime 10000 ms, auth and secure both on PRUDP endpoint 1 — [nex/authentication.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/nex/authentication.go), [nex/secure.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/nex/secure.go)
- Auth server hands out a `prudps` secure station URL (host, port, CID=1, PID=2, sid=1, stream RVSecure, public) and calls `ConfigurePNValidation([]string{"0011D701"})` — [register_common_authentication_server_protocols.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/nex/register_common_authentication_server_protocols.go)
- Login validation accepts loginData of type NintendoLoginData, AccountExtraInfo (3DS NEXToken) or AuthenticationInfo; the token is exchanged with Pretendo's account gRPC for that game server ID; must be a NEX token, system type WUP or CTR, unexpired, PID matching, access level >= 0 (else banned) — [common-go globals ValidatePNLoginData](https://github.com/PretendoNetwork/nex-protocols-common-go/tree/main/globals)
- The server fetches each user's NEX password by PID from Pretendo's account server — [globals/password_from_pid.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/globals/password_from_pid.go)

### Inferences
- MH4U most likely uses PRUDP V0 (common for 3DS titles of that era). Not verified: the server repo does not pin a version (nex-go detects it from the packet) and no MH4U capture was found.
- 0x0011D7 matches the unique ID in MH4G JPN's title ID (000400000011D700), so the game server ID appears to be derived from the Japanese original and shared by all regions.
- The client identity that matters is Pretendo's: PID, NEX password and NASC-issued token. A recomp client has no access to these unless the OS layer supplies them from the player's own console/Pretendo account.

### Gaps
- MH4U is absent from [Kinnay's Game Server List](https://github.com/kinnay/NintendoClients/wiki/Game-Server-List); key/ID come only from Pretendo's repo.
- The client's actual NEX library version (3.6.1 is what the server assumes) was not verified against the game binary.

## Q2. Which NEX protocols MH4U uses; is gameplay P2P or relayed

### Takeaway
The server needs only Ticket Granting, Secure Connection, NAT Traversal, Match Making, Match Making Ext and Matchmake Extension. Gameplay is peer-to-peer (the server only matchmakes and brokers NAT punching), and the binary contains both NEX and PIA libraries.

### Cited Findings
- Registered secure-server protocols: SecureConnection (with insecure `Register` enabled), NATTraversal, MatchMaking, MatchMakingExt, MatchmakeExtension, plus a custom stub for GetMyBlockList (returns empty list). No DataStore, Ranking, Messaging, or Capcom custom protocol is registered — [register_common_secure_server_protocols.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/nex/register_common_secure_server_protocols.go)
- Matchmake Extension methods with handlers in common-go: Create/Join/AutoMatchmake* variants, BrowseMatchmakeSession, Open/CloseParticipation, UpdateApplicationBuffer, ModifyCurrentGameAttribute, UpdateMatchmakeSessionAttribute, UpdateProgressScore, GetPlayingSession, community methods, notification data (friend) — [common-go matchmake-extension](https://github.com/PretendoNetwork/nex-protocols-common-go/tree/main/matchmake-extension)
- A matching decompilation project locates a "Network libraries (NEX, PIA)" block at 0x00486160-0x0055E8C8 (EUR config), containing NEX UTF-16 strings (`prudp:/`, `Transport Buffer Thread`, `ConnectionManager`) and PIA strings; 1,552+ functions pair with DQMJ3's network region (NEX 3.9.1 + PIA) — [mh4u-decomp notes/SPLITS.md](https://github.com/YggdrasziI/mh4u-decomp/blob/main/notes/SPLITS.md), [config/eur/config.toml](https://github.com/YggdrasziI/mh4u-decomp/blob/main/config/eur/config.toml) (commit 2026-12-18; the project itself calls the namespace layout a hypothesis)
- MatchMaking::GetSessionURLs returns the host connection's station URLs to a participant (empty if host gone) — [get_session_urls.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/match-making/get_session_urls.go)
- Community claim (anecdotal): online MH games through MH4U make the first player noticed by a monster its host — [GameFAQs thread](https://gamefaqs.gamespot.com/boards/210509-monster-hunter-generations-ultimate/76976018) (snippet)

### Inferences
- A "Gathering Hall" online is a MatchmakeSession (4 players); the hall list is BrowseMatchmakeSession with search criteria.
- After NAT punching, hunt traffic is direct UDP between consoles using PIA (Nintendo's P2P library), not DO/Net-Z and not server-relayed. Strong inference from PIA being linked + NAT traversal + no relay; not confirmed by capture.
- So the recomp's OS layer must allow: DNS, HTTPS to (Pretendo's) NASC with client cert handling or an equivalent, UDP to auth and secure servers, and UDP send/receive to arbitrary peer IP:port from the SAME socket/port that NAT mapping was discovered on.

### Gaps
- PIA version used by MH4U, its session encryption and packet format: not found. ([Kinnay's Pia pages](https://github.com/kinnay/NintendoClients/wiki/Pia-Overview) are the place to start.)
- Which exact RMC methods MH4U calls, its attribute-index meanings (except region, below), and application buffer layout: not documented; needs a capture or decompilation.

## Q3. Pretendo's MH4U/MH4G server: methods, gaps, crossplay, availability, issues

### Takeaway
Public and maintained (github.com/PretendoNetwork/monster-hunter-4-ultimate, last commit 2026-10-04), with MH4U/MH4G crossplay by design. There were 2026 hall-list bugs; the identified root cause was fixed in nex-go and the server's dependency was bumped afterwards, but live status is unconfirmed.

### Cited Findings
- Repo history: initial commit 2024-10-31; "Support crossplay between MH4U and MH4G" 2024-11-05; gRPC token update 2026-07-22; 2026-10-04 update to nex-go v2.3.2 / common-go v2.6.1 / nex-protocols-go v2.3.7, adds health check and friends gRPC — [repo](https://github.com/PretendoNetwork/monster-hunter-4-ultimate) (git log, go.mod)
- Crossplay mechanism: `CleanupMatchmakeSessionSearchCriterias` blanks search attribute index 2 ("related to the region ... to allow MH4U and MH4G users to play together") — [register_common_secure_server_protocols.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/nex/register_common_secure_server_protocols.go)
- Server calls the friends service for friend PIDs (friend-restricted sessions, participation policy 98, are visible only to the owner's friends) — [globals/get_user_friend_pids.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/main/globals/get_user_friend_pids.go), [find_matchmake_session_by_search_criteria.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/matchmake-extension/database/find_matchmake_session_by_search_criteria.go)
- Search filters implemented: attributes (exact or "min,max"; index 1 ignored as selection method), min/max participants, game mode, matchmake system type, vacant/locked/password exclusions, refer_gid, codeword — same file as above
- Passcodes: JoinMatchmakeSession and JoinMatchmakeSessionEx refuse any session with a user or system password; JoinMatchmakeSessionWithParam checks the password; auto-matchmake excludes passworded sessions; Browse strips password and session key from results — [common-go matchmake-extension](https://github.com/PretendoNetwork/nex-protocols-common-go/tree/main/matchmake-extension)
- Issue #3 "Various issues while searching for gathering halls" (duplicates, glitched names with 0 players, vanishing halls) opened 2026-07-29, closed 2026-08-09 in favour of a common-go issue — [mh4u issue #3](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/issues/3)
- common-go issue #71 (same bug, also MHGen, Yo-Kai Watch): cause identified 2026-10-07 as buffers being cloned/not cloned, fixed by nex-go PR #108; issue still shown open — [issue #71](https://github.com/PretendoNetwork/nex-protocols-common-go/issues/71)
- nex-go PR #108 "update Scan on Buffer/QBuffer to clone the data" merged 2026-09-22 and tagged in v2.3.2 (2026-09-25) — [nex-go](https://github.com/PretendoNetwork/nex-go) git log. Latest tags at research time: nex-go v2.3.6 (2026-11-11), common-go v2.7.0 (2026-11-30)
- Forum thread "Gathering Hall Instability - MH4G / MH4U", tagged as current outage, opened 2026-07-30, last activity seen 2026-09-18: connection failures and joining the wrong room — [forum](https://forum.pretendo.network/t/gathering-hall-instability-monster-hunter-4-generations-monster-hunter-4-ultimate/29521) (snippet; may be stale)
- "Announcement 2026-04-02: Games Released to Public": 3DS games left beta; staff say both MH4U and MH4 are supported — [forum](https://forum.pretendo.network/t/announcement-2026-04-02-games-released-to-public/27434?page=2) (snippet)
- User reports of error 006-0612 when joining rooms (also with NAT type B) — [forum](https://forum.pretendo.network/t/error-006-0612-on-monster-hunter-4-ultimate/29078), [older](https://forum.pretendo.network/t/monster-hunter-4-ultimate-006-0612/9256) (snippets; cause not identified)
- Azahar + Pretendo: MH4U crash on creating/joining an online hall (build 2125.1.2); closed stale 2026-09-28, never diagnosed — [azahar #2226](https://github.com/azahar-emu/azahar/issues/2226). Conversely a Feb 2026 guide reports MH4U online working on Azahar Android 2124.3 with own console's system files — [tsunau blog](https://tsunau.wordpress.com/2026/02/10/ayn-thor-play-online-with-monster-hunter-4-ultimate-azahar-emulator-with-pretendo/)

### Inferences
- MH4U and MH4G share one server, access key and ID, so JPN crossplay with the west is intentional. USA and EUR crossplay follows from the same rule (region attribute cleared). Korea was not addressed anywhere found.
- The hall bug is probably fixed on the deployed server (server moved to nex-go 2.3.2 on 2026-10-04, which contains the fix), but deployment was not verified.
- If MH4U joins halls with JoinMatchmakeSession(Ex) rather than WithParam, passcode-protected halls would be unjoinable on Pretendo. Unverified which method the game uses.

### Gaps
- No post-September 2026 statement confirming hall stability. pretendo.network/progress and the forum were not fetchable (403).
- GitHub API for Pretendo repos is blocked in this session, so open issues beyond those fetched were not enumerated.
- Guild card exchange: not mentioned server-side. Likely carried in P2P traffic (inference only; no DataStore is registered).
- khorne-hub/4u-native issues mentioning Pretendo internet mode: none found by search.

## Q4. P2P NAT traversal: station URLs, symmetric NAT / CGNAT, relay

### Takeaway
Clients register local and public station URLs with NAT mapping/filtering flags; the server only forwards InitiateProbe requests. There is no relay on Pretendo's 3DS NEX path, so symmetric-NAT/CGNAT pairs can simply fail.

### Cited Findings
- SecureConnection::Register: server takes the client's local station URL (and public one if supplied); otherwise builds the public URL from the UDP source IP:port of the server connection, flagged public + behind NAT; returns connection ID and public URL — [register.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/secure-connection/register.go)
- ReportNATProperties (natmapping, natfiltering, rtt) stores mapping/filtering on non-public station URLs and sets CID/PID — [report_nat_properties.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/nat-traversal/report_nat_properties.go)
- RequestProbeInitiationExt: server sends an InitiateProbe RMC with the requester's station URL to each target connection ID — [request_probe_initiation_ext.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/nat-traversal/request_probe_initiation_ext.go)
- ReportNATTraversalResult is acknowledged and otherwise ignored; SecureConnection::ReplaceURL swaps a matching URL (code comment calls its own implementation "obviously incorrect") — [report_nat_traversal_result.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/nat-traversal/report_nat_traversal_result.go), [replace_url.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/secure-connection/replace_url.go)
- GetRelaySignatureKey returns an empty address and port 0: "Relay server address. We don't have one" — [get_relay_signature_key.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/main/nat-traversal/get_relay_signature_key.go)
- NAT traversal protocol (ID 3) methods 1-7 are documented — [Kinnay wiki](https://github.com/kinnay/NintendoClients/wiki/NAT-Traversal-Protocol)
- Pretendo support-code mapping: 11x NAT A, 12x B, 22x-00 C, 22x-01 D, 000-99 F — [forum guide](https://forum.pretendo.network/t/guide-detecting-your-nat-type-on-wii-u-and-3ds-consoles/6159) (snippet). Nintendo says restrictive NAT types may fail to connect to each other — [Nintendo support](https://nintendo.com/au/support/articles/troubleshooting-issues-related-to-nat)

### Inferences
- Android on cellular (CGNAT, often address/port-dependent mapping) is at high risk of failing to connect to some peers; same-Wi-Fi/home broadband is much safer. No app-side fix exists short of the game's peers being able to punch through; a relay would require server-side support that Pretendo lacks and that the game may not be able to use.
- Two players behind the same public IP depend on the local station URL being correct, so the OS layer must report the device's real LAN IP (not 0 or 127.0.0.1).
- NAT type detection on 3DS goes through frd (DetectNatProperties/GetNatProperties) and/or NEX's NAT check servers; the OS layer must answer it truthfully or plausibly.

### Gaps
- How MH4U's PIA does NAT check (which check servers, which ports) was not verified; see [Kinnay NAT Check Server](https://github.com/kinnay/NintendoClients/wiki/NAT-Check-Server).
- No MH4U-specific report on CGNAT/hotspot success rates.

## Q5. Online features gated by other services (DLC, event quests, StreetPass, chat, friends)

### Takeaway
The DLC menu needs an online handshake (frd:u RequestGameAuthentication and then Capcom's download service, which is gone). Pretendo's own event-quest/DLC support is at best uncertain; 4u-native instead imports the player's own files.

### Cited Findings
- 4u-native README: "the game's own DLC menu needs an online service that no longer exists, so a save that never got it can't get it now"; event quests are extdata files quest1..quest5 (USA extdata 00001263, EUR 00001261) imported from the user's own copy — [README](https://github.com/khorne-hub/4u-native/blob/main/README.md) (commit 498d508, 2026-12-13)
- Its source comment specifies: the console's DLC menu sets save flags 0xFE/0xFF "after an online step (frd:u RequestGameAuthentication) that no emulator answers" — [mh4n/port/src/hooks.cpp](https://github.com/khorne-hub/4u-native/blob/main/mh4n/port/src/hooks.cpp) (~line 3495). Since 1.0.1 the port sets flag 0xFE itself when DLC is installed (same file)
- Maintainer: event quests could not be imported before 1.0; the app ships none — [4u-native issue #22](https://github.com/khorne-hub/4u-native/issues/22)
- Pretendo forum (April 2026): the game needs the userID from the service token shared with the download server for event quests/bonuses to be saved properly, "currently a potential security issue" — [forum](https://forum.pretendo.network/t/announcement-2026-04-02-games-released-to-public/27434?page=2) (snippet; may have changed since)
- A community (non-Pretendo) MH Oldschool download server exists for 3DS/WiiU Monster Hunter DLC; it needs a NEX handshake first, then redirects to the download site — [forum guide](https://forum.pretendo.network/t/how-to-access-mh-oldschool-monster-hunter-dlc-servers-for-3ds-and-wiiu/10126), [MH Oldschool guide](https://mholdschool.com/viewtopic.php?p=3668) (snippets)
- Current 4u-native frd:u is Azahar's stub: no friends, nothing online; GetMyPassword, RequestGameAuthentication, GetGameAuthenticationData, RequestServiceLocator, GetServiceLocatorData, DetectNatProperties, GetNatProperties are all unimplemented — [frd_u.cpp](https://github.com/khorne-hub/4u-native/blob/main/mh4n/native/src/services/frd/frd_u.cpp)
- Current 4u-native soc:U deliberately behaves as a host with no network (connect/send = ENETUNREACH, DNS fails, only 0.0.0.0 bind) — [soc_u.cpp](https://github.com/khorne-hub/4u-native/blob/main/mh4n/native/src/services/soc/soc_u.cpp)

### Inferences
- These two stubs are the core work for the PR: real sockets/DNS (plus ssl/http if NASC is done in-process) and frd game authentication returning Pretendo's locator + token, plus the account credentials the NEX library needs for Kerberos.
- StreetPass/guild quests are local (cecd / local wireless) features, not part of internet mode. Unsourced.
- The BOSS/SpotPass route does not appear to be involved in MH4U event quests (they are in-game downloads stored in extdata). Unverified.

### Gaps
- Whether the game has any in-hall voice/text chat path through the server: no Messaging protocol is registered, so chat is presumably P2P (preset/typed messages); unsourced.
- Friend-presence features in-game (joining a friend's hall) need the friends server; exact calls MH4U makes not found.
- Current (late 2026) state of Pretendo event-quest hosting: not found.

## Q6. Version/compat constraints and anti-cheat

### Takeaway
No server-side game-version, DLC or save validation exists in Pretendo's MH4U server; the gate is a valid, non-banned Pretendo NEX token. Version compatibility between players is enforced by the game itself.

### Cited Findings
- Server-side login checks are token, token type, system type, expiry, PID match and ban level only; no title version, save or DLC checks in the MH4U server code — [repo](https://github.com/PretendoNetwork/monster-hunter-4-ultimate), [common-go globals](https://github.com/PretendoNetwork/nex-protocols-common-go/tree/main/globals)
- NASC LOGIN transmits gamever (title version), mediatype, serial number, MAC, FCD cert — [NASC wiki](https://github.com/kinnay/NintendoClients/wiki/NASC-Server); Pretendo setups require files from your own console — [tsunau blog](https://tsunau.wordpress.com/2026/02/10/ayn-thor-play-online-with-monster-hunter-4-ultimate-azahar-emulator-with-pretendo/)
- 4u-native (local/rooms): everyone needs the 1.3.0 update; a different version doesn't find the hall; USA-with-USA, EUR-with-EUR for hubs — [README](https://github.com/khorne-hub/4u-native/blob/main/README.md)
- The same blog used a "1.1 update" CIA with Azahar (conflicts with the "1.3.0" naming; possibly a different version numbering or older patch) — [tsunau blog](https://tsunau.wordpress.com/2026/02/10/ayn-thor-play-online-with-monster-hunter-4-ultimate-azahar-emulator-with-pretendo/)

### Inferences
- Recomp and stock-3DS players should both be on 1.3.0; the game likely encodes version in session attributes/game mode, so mismatches just don't list.
- The server cannot tell a recomp client from a console if the OS layer presents the same credentials and protocol behaviour (the game's own NEX code runs). Risks are account-level: Pretendo ban policy and use of console-unique data (certificates, serial) from another environment.
- Behavioural difference that could matter: recomp mods/cheats or different frame pacing affect P2P sync with consoles (README notes emulator players drop on stutter in rooms).

### Gaps
- Pretendo's policy on recompiled/emulated clients and anti-cheat for MH4U: not researched/found.
- Whether DLC presence is checked between peers for DLC content in quests: not found.
- Whether Europe's game actually matches USA's hall list in practice: no user confirmation found.
