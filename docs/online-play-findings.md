# Online play: consolidated findings for the Online Play node

Branch `claude/hopeful-wright-gm9cb0`, 2026-12-28. Compared against `docs/PRD-online-play-node.md` on branch `claude/online-play-node-prd`.

Tags: **[ran/tested]** executed (tests only, never the game); **[read in code]** read in source or published docs source; **[inferred]** reasoning, search snippet or unverified.

Source shorthand: `R/` = `docs/pretendo/research/`; `SEQ` = `R/game_online_call_sequence.md`; `NEX` = `R/mh4u_nex_protocol.md`; `ARCH` = `R/pretendo_3ds_architecture.md`; `AZN` = `R/azahar_online_implementation.md`; `S/` = `mh4n/native/src/services/`; `PN:` = `https://github.com/PretendoNetwork/`; `AZ:` = `https://github.com/azahar-emu/azahar/blob/303e667/src/`; `KW:` = `https://github.com/kinnay/NintendoClients/wiki/`.

Where notes disagree on which commands the game sends, `SEQ` wins over `R/recomp_gap_analysis.md`, `AZN` and `NEX`.

## 1. Summary

1. The branch gives the port host sockets (`--internet`), a NASC login in `frd:u`, HTTPS in the Android and PC apps, a settings switch and in-session guards.
2. Tested with unit tests only. Never run with the game, a real server or a console. Neither app was built.
3. Login still needs `LocalFriendCodeSeed_B`, `SecureInfo_A` and an existing account typed into `account.ini`. The values are only format-checked.
4. The headless runner has no HTTPS transport, so it cannot complete a login.
5. A node needs: NASC, the MH4U NEX auth and secure servers, a NAT check, and for 3DS consoles a friends server with account creation.
6. Pretendo's MH4U server needs PostgreSQL and two gRPC services, so it cannot run unchanged under the node PRD's "no Postgres".
7. The Nimbus NASC URL is compiled in, with room for 37 characters.
8. Hunt traffic is peer to peer with no relay.
9. Biggest unknown: whether the recompiled game's own online code runs.

### Running what exists

Build and test (from the repo root; CMake >= 3.25, C++20; these command lines were not re-run for this document):

```
cmake -S mh4n/native -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build -R 'frd_online_test|soc_host_test|other_services_test|cfg_test|platform_test'
```

Runner (needs your own game folder and recompiled code library; `mh4n/native/runner/main.cpp`):

```
mh4u_native_runner PROGRAM --code LIB --user DIR --internet --internet-domain app.nintendowifi.net=DOMAIN
```

- `--internet`: `soc:U` uses the host network and `frd:u` loads the identity. Off by default (`S/soc/soc_u.cpp:76-81`).
- `--internet-domain FROM=TO`: rewrites a DNS suffix in the game's lookups (`S/soc/soc_host.cpp:458-463`).
- Trace: add `--trace-ipc FILE --trace-ipc-full --trace-svc FILE`. Traces can hold the PID and login token: never commit or share them.
- App: gear > Multiplayer > **Internet play (3DS consoles)**, then **Server domain** (stands for `app.nintendowifi.net`), then Save and restart. In game: Gathering Hall > Internet (`README.md`, "Internet play with 3DS consoles (experimental)").

Identity folder `<user>/online/` (Android `Android/data/com.mh4u.native/files/user/online`; PC `user\online` beside `MH4U.exe`). Checks in `S/frd/nasc.cpp:134-196`:

| File | Required content |
|---|---|
| `LocalFriendCodeSeed_B` | 0x110 bytes, last 8 not all zero |
| `SecureInfo_A` | 0x111 bytes; serial at 0x102 (up to 15 printable chars) starting with one of `CSAYQN` |
| `account.ini` | `nasc_url` (must start `https://`), `mac` (12 hex, `:` or `-` allowed), `pid` (non-zero decimal), `password` (16 printable), `pid_hmac` (8 printable); `#`/`;` comments |

## 2. Findings

### (a) Calls MH4U makes, and what the port does

- **a1** `mh4u-decomp` holds no service code; the command list comes from `find_services.py` run on the real USA 1.3.0 code, published by upstream. It lists commands, not order or arguments. Source: `SEQ` section 0; https://github.com/CompaLarios18/MH4UltimateDC branch `native`, `docs/research/service-commands.md`. **[read in code]**
- **a2** `frd:u` commands the game contains: 01 HasLoggedIn, 03 Login, 04 Logout, 05 GetMyFriendKey, 08 GetMyPresence, 10 GetMyPassword, 11-13 friend list/presence/name, 17, 1C, 1E UpdateGameMode, 20/22 notifications, 23 GetLastResponseResult, 27 ResultToErrorCode, 28 RequestGameAuthentication, 29 GetGameAuthenticationData, 2A/2B service locator, 32, 33, 34. **Never sent:** IsOnline 02, DetectNatProperties 2C, GetNatProperties 2D, 07, 09, 0A, 21, 1F, 2E. Source: `SEQ` section 1. **[read in code]**
- **a3** `ac:u`: 01, 04 ConnectAsync, 05, 08, 09, 0A GetLastErrorCode, 0D GetWifiStatus, 11, 13, 24, 27, 2D, 30, 3E, 40. GetStatus 0C is never sent. Source: `SEQ` section 1. **[read in code]**
- **a4** `soc:U` is UDP only in effect: 01, 02, 05, 07-0A, 0B, 0C, 0D gethostbyname, 12, 13, 14 poll, 16 gethostid, 17, 19, 1A GetNetworkOpt, 20 SendToMultiple. No connect, listen, accept or getaddrinfo. Source: `SEQ` sections 1 and 4. **[inferred]** (absence is read from the census; several entries' service is inferred)
- **a5** `ssl:C` has no request site. `http:C` has 21 commands, probably only for the DLC menu. There is no `act:u` NEX-token command, so NEX credentials come from `frd:u`. Source: `SEQ` sections 1, 5. **[read in code]**
- **a6** Order for Internet mode: frd SetClientSdkVersion > ndm exclusive state > ac CreateDefaultConfig, ConnectAsync, GetConnectResult > frd HasLoggedIn/Login > GetMyFriendKey > GetMyPassword > RequestGameAuthentication (0x00280244: game server ID, in-game name, SDK version, PID, event) > GetGameAuthenticationData (0x29, 0x138 bytes) > soc InitializeSockets > NEX auth over UDP > LoginEx > secure server > NAT check and Register > hall create/browse/join > NAT traversal and peer to peer. Source: `SEQ` section 2. **[inferred]**
- **a7** Before the branch the first failing call was `frd:u` 0x28: result 0 and the event never signalled. Friend key was all zero; every host connect/send was ENETUNREACH; `http:C` failed every request. Source: `R/recomp_gap_analysis.md` sections 0, 2, 3 (upstream 4u-native at 498d508). **[read in code]**
- **a8** Now, with `--internet` and a valid identity: 05 gives the real PID and friend code (SHA-1 based), 10 the password, 28 posts to NASC on a host thread and always signals the event, 29 returns the reply, 23/27 give errors as 002-xxxx. A newer request supersedes an older one. Source: `S/frd/frd_u.cpp:120-135, 248-257, 385-481`; `S/frd/nasc.cpp:198-202`; `mh4n/native/tests/frd_online_test.cpp`. **[ran/tested]**
- **a9** Fixed answers with `--internet`: 0 friends, empty presence and names, UpdateGameMode accepted, no notifications ever, friend add refused, **service locator 2A always refused** (DLC menu stays dead). No friends-server session. Source: `S/frd/frd_u.cpp:396-511`. **[read in code]**
- **a10** `ac:u` 0A, 11, 24 are now answered, with or without `--internet`. Source: `S/ac/ac.cpp` (commit 9f4e718). **[read in code]**
- **a11** `soc:U` with `--internet`: one non-blocking host socket per guest socket, blocking calls and poll emulated by a 1 ms pump on game time, real `gethostid`/IP info/`getsockname`, DNS on its own thread. TCP and name calls the game never sends are implemented too. Source: `S/soc/soc_u.cpp:35-37, 531-555, 1636-1720`; `mh4n/native/tests/soc_host_test.cpp` (loopback). **[ran/tested]**
- **a12** The local address is found by routing a UDP socket to 8.8.8.8 (nothing sent). A LAN with no default route yields address 0, which would put 0.0.0.0 in the station URL; matters for a LAN-only node. Source: `S/soc/soc_host.cpp:418-430`; review of 35ecf04 (N5). **[inferred]**
- **a13** The game does its own NAT check: `nncs1/nncs2.app.nintendowifi.net`, UDP 10025 and 10125, replies may come from another IP or port. Source: `SEQ` section 4; `KW:NAT-Check-Server`. **[inferred]**

### (b) What the game needs from login, game server and friends service

**NASC (the login web call)**

- **b1** Request the port sends: HTTPS POST to `nasc_url`, form-encoded, every value in Nintendo base64 (`+`>`.`, `/`>`-`, `=`>`*`); headers `X-GameId`, `User-Agent: CTR FPD/0010`; fields gameid, sdkver, titleid, gamecd, gamever, mediatype, makercd, unitcd, macadr, bssid, apinfo, fcdcert, devname, servertype, fpdver, devtime, lang, region, csnum, uidhmac, userid, action=LOGIN, ingamesn. **It sends no password.** Source: `S/frd/nasc.cpp:204-250`; `frd_online_test.cpp`. **[ran/tested]**
- **b2** Reply the port accepts: HTTP 200, form-encoded, Nintendo-base64 `returncd` (`001` = success), `locator` (`host:port`, host under 32 chars), `datetime` (14 digits `yyyymmddHHMMSS`), `token` (under 256 chars, must decode to non-empty). Anything else is failure code 999. Redirects are not followed. Source: `S/frd/nasc.cpp:252-284`; `S/frd/nasc.h:65-75`. **[ran/tested]**
- **b3** Pass the token on still encoded: Pretendo hashes the encoded text it issued and compares the string the client sends. Source: `SEQ` section 3; `PN:account/blob/master/src/services/nasc/routes/ac.ts` (lines 80-83). **[inferred]** (strong)
- **b4** Pretendo's NASC: required fields action, fcdcert, csnum, macadr, titleid, servertype, gameid; verifies the LFCS certificate signature (121), serial per certificate (150), uidhmac (122/153), ban (102), game server id (152). Token is 112 random bytes, 1 hour. A node can drop the identity checks. Source: `PN:account/blob/master/src/middleware/nasc.ts`, `.../routes/ac.ts`. **[read in code]**
- **b5** Whether production NASC demands the console-common client certificate `ctr-common-1` is unknown; the port cannot send one. A node must not require it. Source: `mh4n/native/include/mh4n/https_post.h:9-10`; `ARCH` SSL. **[read in code]**

**Game server (NEX)**

- **b6** Login is PRUDP over UDP: TicketGranting LoginEx with username = PID string, extra data carrying the NASC token; Kerberos key = password MD5-hashed `65000 + pid % 1024` times. **The server must know each PID's password.** Source: `PN:nex-protocols-common-go/blob/master/ticket-granting/login_ex.go`; `PN:nex-go/blob/master/kerberos.go`. **[read in code]**
- **b7** Auth server hands out a `prudps` secure station URL (host, port, CID 1, PID 2). The secure server needs a local station URL in Register or rejects it. Source: `PN:monster-hunter-4-ultimate/blob/main/nex/register_common_authentication_server_protocols.go`; `PN:nex-protocols-common-go/blob/master/secure-connection/register.go`. **[read in code]**
- **b8** Server checks are token, token type, system type, expiry, PID match, ban level. No game-version, DLC or save check. Source: `PN:nex-protocols-common-go/blob/master/globals/authentication.go`. **[read in code]**
- **b9** Which PRUDP version MH4U uses, which RMC methods it calls (including which join method) and the session buffer layout are unknown. PRUDP V0 is the likely version. Source: `NEX` Q1, Q2, Q3. **[inferred]**

**Friends service and account creation**

- **b10** The game server does not need a friends session; the game cannot tell whether `frd` Login is real. Friend-only halls use friend PIDs the server fetches itself. Source: `SEQ` section 6; `PN:monster-hunter-4-ultimate/blob/main/globals/get_user_friend_pids.go`. **[inferred]** (strong)
- **b11** A real 3DS does need more: its friends module calls NASC for game ID 00003200, then logs in to a friends NEX server (access key `ridfebb9`, NEX 1.1.0, Login then RegisterEx with the token). Source: `PN:friends/blob/master/nex/authentication.go`, `.../nex/secure-connection/register_ex.go`. **[read in code]**
- **b12** New account on a 3DS: NASC request with title ID `0004013000003202` and `passwd` (16 chars), no PID/uidhmac; the account server creates the NEX account and PID (range 1000000000-1799999999); the friends server's `AccountManagement::NintendoCreateAccount` returns PID and 8-char PID HMAC. Source: `PN:account/blob/master/src/middleware/nasc.ts` (around lines 185-220); `PN:friends/blob/master/nex/account-management/nintendo_create_account.go`. **[read in code]**
- **b13** How little of the friends protocol a console accepts as "online" is unknown. Source: node PRD N5; no note answers it. **[inferred]**

### (c) Pretendo's MH4U server, libraries, licences

- **c1** `PN:monster-hunter-4-ultimate` (read at 6f00f93, 2026-10-04): auth and secure server in one repo, nex-go v2.3.2, common-go v2.6.1. Public since 2025-06. Live uptime untested. Source: `ARCH`, `NEX` Q3. **[read in code]**
- **c2** Access key `d44c6198`, game server ID `0011D701` (all regions), NEX 3.6.1, structure headers on, max silence 10000 ms. Source: `PN:monster-hunter-4-ultimate/blob/main/nex/authentication.go`, `nex/secure.go`. **[read in code]**
- **c3** Game binary links NEX 3.6.1, NEX matchmaking 3.6.1 and PIA 3.9.1 (EUR 1.1). Source: `SEQ` section 1; https://github.com/YggdrasziI/mh4u-decomp `SPEC.md:34`. **[read in code]**
- **c4** Protocols registered: SecureConnection (insecure Register on), NATTraversal, MatchMaking, MatchMakingExt, MatchmakeExtension, GetMyBlockList stub. No DataStore, Ranking or Messaging. Source: `PN:monster-hunter-4-ultimate/blob/main/nex/register_common_secure_server_protocols.go:22-49`. **[read in code]**
- **c5** Matchmake attribute index 2 (region) is blanked, mixing MH4U and MH4G and so presumably USA and EUR. Source: same file. **[read in code]**
- **c6** It needs PostgreSQL (`PN_MH4U_POSTGRES_URI`, `lib/pq`; matchmaking storage is in common-go's `matchmake-extension/database/`), an account gRPC service (token exchange, password by PID) and a friends gRPC service (friend PIDs); all are required at start-up. Source: `PN:monster-hunter-4-ultimate/blob/main/init.go`, `database/connect_postgres.go`, `globals/password_from_pid.go`. **[read in code]**
- **c7** One configured secure host/port (`PN_MH4U_SECURE_SERVER_HOST`) goes to every client. A home node giving its public address needs router hairpinning for players on its own Wi-Fi. Source: `.../nex/register_common_authentication_server_protocols.go`. **[inferred]**
- **c8** Licences (LICENSE files read): account, friends, monster-hunter-4-ultimate, nex-go, nex-protocols-common-go are AGPL-3.0; Nimbus and 3DS-SSL-Patch GPL-3.0; kinnay/NintendoClients MIT. Azahar-derived files here are GPL-2.0-or-later (`mh4n/native/THIRD_PARTY.md`); the port is GPL-3.0 with section 7 terms (`ADDITIONAL-TERMS`: keep credits, mark changes, no "4u-native" name for modified builds). Keep AGPL server code out of the app. **[read in code]**
- **c9** Known problems: duplicate/vanishing halls (mid-2026), fixed in nex-go 2.3.2 which the server now pins, deployment unverified; JoinMatchmakeSession(Ex) refuse passworded halls (only WithParam checks the password). Source: `PN:monster-hunter-4-ultimate/issues/3`, `PN:nex-protocols-common-go/issues/71`, `.../tree/main/matchmake-extension`. **[read in code]**
- **c10** Azahar + Pretendo: one MH4U success report (2025-03) and one undiagnosed crash joining a hall (2026-06). Source: https://github.com/azahar-emu/compatibility-list/issues/14, https://github.com/azahar-emu/azahar/issues/2226. **[inferred]** (user reports)
- **c11** Policy: Pretendo's FAQ (added 2026-11-02) does not support 3DS/Wii U recomp/decomp projects, may act against them, approves only Cemu and Azahar, and bans accounts and consoles. Source: `PN:website/blob/master/src/locales/en_US.json`; `PN:website/issues/481`. **[read in code]**

### (d) The 3DS side

- **d1** Nimbus creates a second local friends account in NASC environment `test` (slot = environment + 1, so prod 1, test 2) and IPS patches point `test` at Pretendo. Needs custom firmware (Luma3DS). Source: `PN:nimbus/blob/main/app/source/states/MainUI.cpp`; `PN:website/blob/master/content/docs/install/3ds.md`. **[read in code]**
- **d2** The NASC URL is compiled into the friends patch at a fixed 38-byte area: **37 characters maximum**. Source: `PN:nimbus/blob/main/patches/friends/src/nasc_url.s`. **[read in code]**
- **d3** The socket patch rewrites exactly the two `nncs` names to `nncs1/2.app.pretendo.cc`, with strings and length hard-coded. Source: `PN:nimbus/blob/main/patches/socket/src/main.s`. **[read in code]**
- **d4** Other patches: ssl (submodule that disables root CA verification), http (rewrites Nintendo domains to pretendo.cc for that account), act, miiverse (own root CA). Source: `PN:nimbus/tree/main/patches`; https://github.com/TraceEntertains/3DS-SSL-Patch. **[read in code]**
- **d5** The patches sit on system modules, so they cannot be limited to MH4U; runtime server choice means rewriting the patch files and reloading the modules, probably a reboot. Source: d1-d4. **[inferred]**
- **d6** Identity files on the console: `LocalFriendCodeSeed_B` and `SecureInfo_A` (`nand:/rw/sys`), `movable.sed`, OTP. PID, NEX password and PID HMAC are in the friends save, whose layout is unverified. Source: `AZN` section 2; `PN:website/blob/master/content/docs/install/azahar.md`; https://github.com/azahar-emu/ArticSetupTool. **[read in code]**
- **d7** No website account (PNID) is needed for this kind of play. Source: `PN:website/blob/master/content/docs/install/3ds.md`. **[read in code]**

### (e) How players connect

- **e1** Server does login, hall search/join and address introduction only; hunt traffic is direct UDP, most likely Nintendo's PIA. No packet capture. Source: `NEX` Q2; c4. **[inferred]** (strong)
- **e2** NAT traversal: client registers local and public station URLs and NAT flags; server forwards InitiateProbe. Source: `PN:nex-protocols-common-go/blob/main/nat-traversal/request_probe_initiation_ext.go`, `report_nat_properties.go`. **[read in code]**
- **e3** No relay: GetRelaySignatureKey returns an empty address ("We don't have one"). Source: `PN:nex-protocols-common-go/blob/main/nat-traversal/get_relay_signature_key.go`. **[read in code]**
- **e4** Symmetric NAT or CGNAT pairs (mobile data especially) may never connect; support home broadband only. A host behind CGNAT cannot be reached by port forwarding or UPnP. Source: `NEX` Q4. **[inferred]**
- **e5** The client must report its real LAN IP and use one UDP port for NAT check and peers; players behind one router depend on the local URL. Source: `SEQ` section 4. **[inferred]**
- **e6** Neither Azahar nor the port does UPnP. Source: `AZN` section 6; no UPnP code under `mh4n/` or `app_native/`. **[read in code]**

### (f) Built on this branch

Commits `main..HEAD`: 012d14e, 71d6722 (docs); 35ecf04 (sockets); 9f4e718 (frd/NASC); 5ff31f9 (apps, guards); 4944690 (review fixes).

| Test (Linux host build of `mh4n/native`, final tree) | Result |
|---|---|
| frd_online_test | 10 pass |
| soc_host_test | 8 pass |
| other_services_test | 26 pass |
| cfg_test | 55 pass |
| platform_test | 33 pass |
| full ctest | 87 of 91 pass. gpu_gx_test, gpu_queue_test, input_live_test fail the same way on unmodified upstream main in the same container; vkprobe_test does not compile there (not compared with upstream) |

| File | What | Test status |
|---|---|---|
| `docs/pretendo/PRD.md`, `R/*.md` | Earlier PRD and research | n/a |
| `S/soc/soc_host.{h,cpp}` (new), `S/soc/soc_u.cpp`, `S/soc/CMakeLists.txt` | Host sockets, DNS rewrite, socket count | soc_host_test, loopback; Windows paths not compiled |
| `mh4n/native/tests/soc_host_test.cpp` | New | passes |
| `S/frd/nasc.{h,cpp}` (new), `S/frd/frd_u.cpp`, `S/frd/CMakeLists.txt` | Identity loader, NASC client, login commands | frd_online_test with a fake transport |
| `mh4n/native/tests/frd_online_test.cpp` (new), `cfg_test.cpp` | Login and ac tests | pass |
| `S/ac/ac.cpp` | GetLastErrorCode, NZone count, AddDenyApType | cfg_test |
| `mh4n/native/include/mh4n/https_post.h` | Transport contract: verify against system trust store, no redirects, no logging | contract only |
| `mh4n/native/include/mh4n/internet_session.h` | "Online" = any host socket open | soc_host_test |
| `app_native/pc/pc_https.cpp`, `pc/pc.cmake` | WinHTTP transport | compiles and links with MinGW, **never run** |
| `app_native/https_android.cpp`, `.../java/com/mh4u/port/OnlinePost.java`, `GameActivity.java`, `CMakeLists.txt` | Android transport | only `OnlinePost.java` run, on desktop Java against a local HTTPS server |
| `app_native/app_settings.{h,cpp}`, `settings_panel.cpp` | `[Network] InternetPlay`, `InternetDomain`; rows, warning, identity status | not built |
| `app_native/android_main.cpp`, `pc/pc_main.cpp` | Pass the options; never pause while online | not built |
| `mh4n/port/src/online.cpp`, `platform.h`, `native/src/platform/platform_native.{h,cpp}` | While online: game's own monster health, no Caravan quests in the hall | platform_test |
| `mh4n/native/THIRD_PARTY.md`, `README.md`, `README.es.md` | Notices and user docs | n/a |

- **f1** The test counts above. Source: run by the lead on the final tree. **[ran/tested]**
- **f2** Neither app was built (no Android SDK/NDK or SDL3). Status per file is in the table. **[ran/tested]**
- **f3** The HTTPS transport is registered only by the apps (and the test). The runner logs "this build has no HTTPS" and the login fails. Source: `app_native/pc/pc_https.cpp:82`, `app_native/https_android.cpp:51`, `S/frd/frd_u.cpp:454-469`. **[read in code]**
- **f4** While any host socket is open the game does not pause (menu, background, minimise); cheats are not turned off automatically. Source: `app_native/android_main.cpp`, `pc/pc_main.cpp` (5ff31f9); `README.md`. **[read in code]**
- **f5** In the earlier PRD but not built: import UI, per-server warning acceptance, automatic save backup, game-version warning, account registration. Source: `docs/pretendo/PRD.md` FR-3, FR-4, FR-13, FR-14; branch diff. **[read in code]**
- **f6** Open review items: traces can hold the PID and token although the header comment does not say so (`mh4n/native/src/ipc/trace.cpp:28`); no warning when `--internet` is given without `--internet-domain`; `--internet` gives the real PID to Local Play too, effect on rooms unknown. Source: review of 35ecf04/9f4e718 (N7, N8); `SEQ` section 6. **[read in code]**
- **f7** Server domain is a suffix rewrite: a bare IP `a.b.c.d` passes the settings check but turns lookups into `nncs1.a.b.c.d`, which will not resolve. The node needs a DNS name with `nncs1.`/`nncs2.` subdomains (or a code change). Source: `S/soc/soc_host.cpp:458-463`; `app_native/settings_panel.cpp` `check_domain`. **[inferred]**

## 3. Dead ends already ruled out

- **x1** `mh4u-decomp` for call order: EUR 1.1 (USA is the paused 1.0 cartridge), network block located but not decompiled, no service calls found by grep. Source: `SEQ` section 0. **[read in code]**
- **x2** Porting Azahar's login: it has no NASC code; it runs the real `friends` system module (LLE), which a static recompilation cannot. Its `frd` 0x28/0x29 are null. Source: `AZ:core/hle/service/service.cpp`, `AZ:core/hle/service/frd/frd_u.cpp`. **[read in code]**
- **x3** Citra: unsupported by Pretendo. Source: `PN:website/blob/master/content/docs/install/citra.md`. **[read in code]**
- **x4** Joining the port's rooms/hubs from a 3DS: they carry Local Play frames, a different protocol from NEX. Source: `R/recomp_gap_analysis.md` section 6. **[read in code]**
- **x5** Writing a NEX/PRUDP/PIA client for the game server: the game contains it and it runs recompiled. Source: `R/recomp_gap_analysis.md` section 0. **[inferred]** (until a run shows it)
- **x6** `ssl:C`, `act:u` tokens, live `http:C`, `frd` NAT commands: never needed for the hall (a2, a5). Source: `SEQ` sections 1, 7. **[read in code]**
- **x7** Copying Azahar's TLS setting: it disables certificate verification. Source: `AZ:core/hle/service/http/http_c.cpp`. **[read in code]**
- **x8** Getting an account via Azahar setup: Artic Setup Tool copies no account or save. Source: `PN:website/blob/master/content/docs/install/azahar.md`. **[read in code]**

## 4. Open questions, most blocking first

| # | Question | Cheapest way to settle it |
|---|---|---|
| 1 | Does the recompiled game's online code run, and in what order does it call? | Owner runs the **app** (the runner has no HTTPS) or the runner to the first failure, with synthetic identity files and a stub NASC that points at a UDP listener; trace. No console needed |
| 2 | Which callers reach each request (hall or DLC menu)? | `mh4n/tools/find_services.py --detail` on the owner's dump, about a minute |
| 3 | Which field decides login success (`nascResult`, assumed 1, or 0x23)? | Same run as 1, replaying 0x29 with 0 then 1 |
| 4 | PRUDP version, LoginEx data type, RMC and join methods | UDP capture on the stub listener, then run against Pretendo's server code locally |
| 5 | Minimum friends server and account creation a 3DS accepts | Modded 3DS against a local `PN:account` + `PN:friends`, log requests, then cut down |
| 6 | Does a 3DS with the SSL patch accept the node's certificate (self-signed, IP)? | Same setup: serve a self-signed NASC and watch for the request |
| 7 | How the homebrew changes the server address at run time | Read Nimbus's patch install and Luma IPS loading; try swapping two prebuilt IPS files |
| 8 | NAT check with one public IP | Run NAT check server with one address; see the NAT type the game reports and whether it still punches |
| 9 | Do strict routers or CGNAT block the family's pairs? | Each player reports NAT type and whether they are on CGNAT; then one hunt per pair |
| 10 | Game version and region mix (port needs 1.3.0; a guide mentions EUR 1.1) | Everyone reports version/region; one cross-region hall test |
| 11 | Do local rooms still work with `--internet` on (real PID)? | Two port devices, switch on, one local hall |
| 12 | Where the friends save keeps PID/password/HMAC (only if importing a Pretendo account) | Dump one and compare with what `frd` 0x05/0x10 return on the console |

## 5. Contradictions and gaps against the node PRD

Each: what the PRD says / what was found / smallest change.

- **k1 (i) Identity and account.** PRD (section 3, N4): the port makes its own identity, needs no dump, gets an account on first contact. Branch: refuses without seed, SecureInfo and typed pid/password/pid_hmac; never registers; the port's existing random IDs include no seed or serial. **Change:** the loader checks format only, so a node that verifies nothing already works with synthetic files. Have the port generate them (and PID, password, HMAC) on first use, and send `passwd` in its first LOGIN so the node stores it (b6: the node must know it; trust on first use). About one function plus one field; no friends NEX client in the port. `S/frd/nasc.cpp:134-196, 204-250`. **[read in code]**
- **k2 (ii) TLS.** PRD (L1, L5): nodes are bare addresses, no dynamic-DNS name. Branch: `nasc_url` must be `https`, and both transports verify against the system store, so a self-signed or bare-IP node is refused. **Change:** an optional certificate pin (SHA-256) in `account.ini`, delivered with the node list and checked in `pc_https.cpp` and `OnlinePost.java`; or give nodes public DNS names with public certificates. Do not add a "verify off" switch. `S/frd/nasc.cpp:174-177`; `https_post.h`. **[read in code]**
- **k3 Server address in the port.** PRD P4/L3: node list and typed address in the port's Internet menu. Branch: NASC URL lives in `account.ini`; the settings field is only the DNS suffix for NAT check. **Change:** have the settings/list write both the NASC URL and the domain; accept an explicit host for `nncs` when the node is an IP (f7). **[read in code]**
- **k4 (iii) Pretendo's recomp policy.** PRD: silent; option B ("everyone uses Pretendo") is rejected only because of the dump. Finding: Pretendo does not support recomp clients and may ban, including the console whose identity is presented (c11). **Change:** add that to option B and section 7; state that the port must not be pointed at Pretendo without their approval. **[read in code]**
- **k5 NAT check versus scope.** PRD section 7 proposes leaving a check pointed at Pretendo; section 6 excludes any connection to Pretendo's live services. **Change:** host the check on the node with one IP and accept weaker NAT detection (open question 8), or record the exception and its policy risk. **[read in code]**
- **k6 "Copy, don't rewrite" versus "no Postgres".** PRD section 3, N2, N4, N6: copy Pretendo's small server, one program, local file. Finding: it requires PostgreSQL and account and friends gRPC, with matchmaking storage inside common-go (c6). **Change:** budget replacing the storage and the two gRPC clients (the latter are small: token lookup, password by PID, empty friend list); or relax N6 and bundle Postgres for Milestone 1. **[read in code]**
- **k7 Friends service size.** PRD N5: "minimum to count as online", size unknown. Finding: a new 3DS account needs NASC registration plus a PRUDP friends server with account creation (b11, b12). **Change:** make N5 an explicit server component: NASC for 00003200, Login, RegisterEx, NintendoCreateAccount, with stubs for the rest. **[read in code]**
- **k8 Homebrew server choice.** PRD H1, H2, H4: address set to the picked node without rebuilding; limit to MH4U if possible. Finding: URL compiled into the patch (37-char limit), `nncs` names hard-coded, patches are system-wide (d2, d3, d5). **Change:** homebrew writes the URL and names into the IPS at selection time and reboots; drop H2's per-game limit; cap node URLs at 37 characters. **[inferred]**
- **k9 Second account slot.** PRD H3 and decision 2: a separate Caravan account, original untouched. Finding: Nimbus's `test` slot is where a console's Pretendo account lives, so relatives already on Pretendo would have it repurposed or need switching. **Change:** use the `dev` environment (slot 3) for Caravan, unverified; in any case say what happens to an existing Pretendo account. **[inferred]**
- **k10 State of the port.** PRD section 3 and P1/P2: Internet mode off, 0x28 unanswered, `ssl:C` missing, commands 2A-2D may be needed. Finding: P1 and most of P2 exist on this branch; `ssl:C` is never called; 2C/2D are never sent; 2A/2B is the DLC locator; P3 can be dropped. **Change:** base the PRD on this branch and reword section 3, P2, P3. **[read in code]**
- **k11 Milestones 0 and 1.** PRD: M0 needs no new code; M1 runs against Pretendo's server unchanged. Finding: without an identity the trace ends at a refused login; unchanged, the server needs Pretendo's account and friends stack plus Postgres. **Change:** M0 uses synthetic files and a stub NASC; M1 runs the full open-source stack or a gRPC stub. Also the branch must be built for Windows first. **[inferred]**
- **k12 Certainty of peer to peer.** PRD section 3 states it as read from server source. Finding: the server source shows no relay and no game-data protocol; direct PIA traffic is inference, never captured (e1). **Change:** mark it as to be confirmed at Milestone 1. **[read in code]**
- **k13 LAN hosting.** PRD section 4 and milestone 3: same Wi-Fi then internet. Finding: one secure address for everyone (c7); port's local IP is 0 without a default route (a12). **Change:** node answers with the address matching the client's subnet. **[inferred]**
- **k14 Not in the PRD.** Same game update (1.3.0) and region expectations; passworded halls may be unjoinable (c9); port-only cheats stay on unless the user turns them off; save backup before first online play (earlier PRD FR-13) is not built. **Change:** add them to requirements and risks. **[read in code]**

Between the notes: `R/recomp_gap_analysis.md`, `AZN` and `NEX` expect `ac` GetStatus or `frd` NAT commands to matter; `SEQ`, based on the command census, says they are never sent and is better supported. `docs/pretendo/PRD.md` calls the nex-go licence unverified; its LICENSE file is AGPL-3.0 (c8). `docs/pretendo/research/nex_credentials_export.md` did not exist when this was written.
