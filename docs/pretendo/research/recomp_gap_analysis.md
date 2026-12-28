# 4u-native network layer: gap analysis for Internet mode (NEX / Pretendo)

Target: `/home/user/khorne-hub/4u-native`, HEAD 498d508, shallow clone, read only. Static reading; nothing was built or run, no game binary.
Paths are relative to the root; `S/` = `mh4n/native/src/services/`, `N/` = `mh4n/native/`.
Tags: **[R]** read in source, **[I]** inferred. "False success" = command listed without a handler (section 2).

## 0. Headlines
- The Internet path has no network behind it. soc:U is an in-memory model of a host whose network is down, http:C fails every request, frd:u fakes a login with an all-zero friend key, ssl:C does not exist. [R]
- First call with no working answer: **frd:u 0x0028 RequestGameAuthentication** (`S/frd/frd_u.cpp:101`). It returns result 0 and never signals its event. [R] The game then waits or times out. [I]
- The game's NEX/PRUDP client is in the game's own code and runs recompiled, so the port needs console services (friends/NASC and UDP sockets), not a NEX client for the game server. [I; `S/nwm/nwm_uds.cpp:234` refers to the game's NEX dropping a silent host]
- No patch or flag that hides or blocks the online menu was found by grep over config, hooks and address tables. [R, grep only]
- The console identity is random and not importable: no PID, NEX password, LocalFriendCodeSeed or SecureInfo. [R]

## 1. Architecture
| Topic | Finding |
|---|---|
| Layout | `mh4n/native` runtime; `mh4n/port/src` game hooks; `app_native` Android + Windows app (shared C++/ImGui UI); `mh4n/tools` recompiler; `mh4n/config` tables [R] |
| Dispatch | `N/src/ipc/manager.cpp` SendSyncRequest reads the TLS command buffer, `Request::Translate`, then `Service::Handle` (`N/src/ipc/service.cpp:49-56`) [R] |
| Async replies | A handler returns `Handled::Deferred`, the guest thread sleeps, `Complete(request, reply)` ends it from any host thread (`N/include/mh4n/ipc.h` ~654-659) [R] |
| Threads | Only the scheduler's host thread may touch kernel objects; `Kernel::Post` is the door in (`N/include/mh4n/kernel.h` ~21-29, 171, 672). Precedent for a network thread: `S/nwm/nwm_uds.cpp:2066` [R] |
| Registry | `MH4N_REGISTER(ServiceFactory, "soc:U", ServiceFactory(lambda, max_sessions))` (end of `S/soc/soc_u.cpp`); shared state via `context.State<T>("key")` [R] |
| Unhandled command | Logs once, replies `MakeReply(1,0)` + result 0 (`N/src/ipc/service.cpp:58-65`). Output words stay stale. This makes gaps silent. [R] |
| Unregistered service | `S/srv/srv.cpp` GetServiceHandle: waits forever when asked to wait, else 0xD0406401 [R] |
| CMake | `mh4n_module(SOURCES.. DEPENDS.. THIRD_PARTY..)` in per-directory CMakeLists, globbed, linked WHOLE_ARCHIVE. New modules/tests need no central edit (`N/CMakeLists.txt`). C++20, CMake >= 3.25 [R] |
| Tests | doctest, one binary per `N/tests/*_test.cpp`, globbed, run by `ctest`. App builds set MH4N_TESTS OFF (`app_native/CMakeLists.txt:11`) [R] |
| Tests that pin offline behaviour | `N/tests/other_services_test.cpp`: 576 act, 615 frd (asserts zero key and "unimplemented" lines), 1260/1320/1463/1680/2733 soc, 1817/1923/2030 http; `cfg_test.cpp:2108,2174` ac. Real networking must be opt-in. [R] |
| Options | `MH4N_OPTION("runner", "--x", "ARG", "help")`; apps build the args at `app_native/android_main.cpp:908-1060`, `app_native/pc/pc_main.cpp:1345-1408` [R] |
| Un-recompiled code | A fallback interpreter runs functions missing from the code library and logs them (`N/src/cpu/interp/interp.h:1-15`). It is an empty module if the build lacks Python 3 or the tools (`CMakeLists.txt:2-35`) [R] |

**PR conventions [R].** Azahar-derived files carry a "Derived from Azahar ... at 5f3306d1..." header with a list of departures, and an entry in `N/THIRD_PARTY.md`. UI text is bilingual (`en_es`), README has `.es`. `CHANGELOG.md` and `VERSION` exist. Logs contain no user-typed data. No CONTRIBUTING file and no `.github` in this copy; the README says upstream (CompaLarios18/MH4UltimateDC, `native` branch) holds docs, CI and Python tests.
**Licence [R].** GPL-3.0. `ADDITIONAL-TERMS` (section 7): keep credits and notices, mark modified versions as changed, no right to the "4u-native" name for a modified version. Nothing restricts network features. The repo ships no game code or keys (README; `.gitignore`; `mh4n/tools/check_no_game_data.py`), so console certificates and keys must be supplied by the user. [I]

## 2. Services
Classes: REAL, STUB-OK (deliberate success), STUB-ERR, FALSE-OK (no handler, result 0, no data), ABSENT.

### frd:u (`S/frd/frd_u.cpp`, 291 lines) [R]
| Command | State |
|---|---|
| Login | STUB-OK: signals the event after 500 ms of game time, no network (138-150) |
| HasLoggedIn, IsOnline | STUB-OK: return the fake flag (123-134) |
| GetMyFriendKey | STUB-OK: PID 0, friend code 0 (153-160) |
| GetMyPresence | STUB-OK: 0x12C zero bytes (182) |
| GetMyPreference, GetMyProfile, GetMyPlayingGame, GetMyFavoriteGame, GetMyComment | STUB-OK: fixed values |
| GetFriendKeyList, GetFriendProfile, GetFriendAttributeFlags, UnscrambleLocalFriendCode | STUB-OK: no friends / zeros |
| SetClientSdkVersion, GetLastResponseResult | STUB-OK |
| **RequestGameAuthentication 0x28** (header 0x00280244) | **FALSE-OK, event never signalled** (101) |
| **GetGameAuthenticationData 0x29** | **FALSE-OK, buffer unwritten** (102) |
| **RequestServiceLocator 0x2A** (0x002A0204), **GetServiceLocatorData 0x2B** | **FALSE-OK** (103-104) |
| GetMyScreenName, GetMyMii, GetMyPassword, GetServerTimeInterval, PrincipalIdToFriendCode, FriendCodeToPrincipalId, IsValidFriendCode, ResultToErrorCode, Detect/GetNatProperties, AttachToEventNotification, Get/SetNotification*, UpdateGameMode*, SendInvitation, GetFriendPresence/ScreenName/Mii, IsIncludedInFriendList, Logout, others | FALSE-OK |

A file comment (21-23) says the game does not send GetMyScreenName/GetMyMii. Headers: `mh4n/tools/find_services.py:425-478`.

### ac:u / ac:i (`S/ac/ac.cpp`, 221 lines) [R]
| Command | State |
|---|---|
| GetStatus (always 3, internet), GetWifiStatus (always 1) | STUB-OK (136-146) |
| CreateDefaultConfig, ConnectAsync (event at once), GetConnectResult, CloseAsync, GetCloseResult, IsConnected, SetClientVersion, SetRequestEulaVersion | STUB-OK (85-194) |
| CancelConnectAsync | STUB-ERR 301/302 (110) |
| GetLastErrorCode, GetCurrentAPInfo, zone/AP scans | FALSE-OK |

Enough to pass "connect to the internet", even with the device offline. [I]

### soc:U (`S/soc/soc_u.cpp`, 1457 lines) [R]
Includes only std and mh4n headers (43-58): **nothing reaches a host socket.**
| Command | State |
|---|---|
| Socket, Close, Bind, Listen, Get/SetSockOpt, fcntl, GetSockName | Emulated on a table (601-667, 1160-1286); fake ephemeral ports |
| Connect | STUB-ERR ENETUNREACH (774-794) |
| SendTo, SendToOther | STUB-ERR, normally ENETUNREACH (860-935) |
| RecvFrom, RecvFromOther | EAGAIN if non-blocking, else waits forever (798-857) |
| Poll | Evaluates the fake state, timeouts in game time (1289-1338) |
| Accept | Never connects |
| GetHostByName / GetAddrInfo | Dotted quads and localhost only; names give ENETUNREACH / EAI_AGAIN (989-1115) |
| GetHostId | 0 (1351) |
| GetNetworkOpt | MAC and IP info answered as zeros (GetNetworkOpt body, ~1396-1428) |
| ICMP*, GetResolverInfo | FALSE-OK |

Reusable: errno, option and poll-bit tables (76-96, 222-255, 313+), parameter checks, deferred requests (194-204, 454-485).

### Others [R]
| Service | State |
|---|---|
| ssl:C | **ABSENT.** Not in the `find_services.py` table either; weak evidence the game does not use it. [I] |
| http:C (`S/http/http_c.cpp`, 1005 lines) | Full context state machine; every request ends "nothing is reachable" (170-176). Default client cert gives 0xD8A0A066 (23-25). Root-cert-chain, SetClientCert, SetProxy FALSE-OK |
| cfg:u/s/i (`S/cfg/cfg_service.cpp`) | cfg:u REAL on a config savegame. LocalFriendCodeSeed, SecureInfo, serial commands (0x0404-0x0408, 0x080B-0x0818) FALSE-OK (32-37) |
| act:u | Initialize, GetErrorCode ok; GetAccountInfo success but writes nothing; NEX token commands FALSE-OK |
| ndm:u | In-memory STUB-OK; GetCurrentState, GetTargetState FALSE-OK |
| boss:U/P | In-memory STUB-OK, tasks never run (`S/boss/boss.cpp:15-22`) |
| nim:aoc | Initialize handled, rest FALSE-OK (`S/nim/nim_aoc.cpp:7-12`) |
| am:app | REAL for imported DLC; tickets FALSE-OK |
| ptm:u/s/sysm | STUB-OK (full battery, Old 3DS) |
| nwm::UDS | REAL local wireless over rooms (`S/nwm/nwm_uds.cpp`, 2107 lines) |
| cecd:u | File-backed store, no radio |
| news:*, dlp:*, am:u/net, nim:u/s, other nwm::*, ps:ps, frd:a/n, act:a | ABSENT |

Shared page: link level 3 and "Internet" state are constant (`N/src/loader/system_pages.cpp:62-64`); its MAC comes from the room or cfg (`S/nwm/nwm_uds.cpp:2085-2100`).

## 3. What happens if the player picks Internet
Order is **[I]** (standard 3DS online flow plus the comment below); each answer is **[R]**.
1. ac:u connect: passes.
2. frd:u SetClientSdkVersion, Login: pass after 500 ms.
3. GetMyFriendKey: all zeros. The game or its NEX library may reject PID 0 here; unknown.
4. **RequestGameAuthentication: first failing call.** Result 0, event never signalled.
5. If that were passed: GetGameAuthenticationData returns no token, then soc:U name lookup, connect and sendto fail with ENETUNREACH.

Corroboration: `mh4n/port/src/hooks.cpp:3496-3506` says the DLC menu's online step is "frd:u RequestGameAuthentication ... that no emulator answers" [R]. This documents the DLC menu; use by the hall's Internet option is [I].
UI and README only tell players to use Local Play (`app_native/chat_app.cpp:94-109`, README 694-778) [R].

## 4. Identity, settings, UI
- Console unique ID blocks are random at first start (`S/cfg/cfg_store.cpp:500-522`); not derived from a real console. MAC in `<user>/sysdata/mac.txt`, random. [R]
- Config file: `<user>/nand/data/000.../sysdata/00010017/00000000/config` (`S/cfg/cfg_store.h:14`). Defaults: country US, server type "L1", EULA accepted (`cfg_store.cpp:118,125,132`). [R]
- No importer for LocalFriendCodeSeed_B, SecureInfo_A, movable.sed, OTP, friends-module save. Save import (SaveActivity, ImportActivity) covers saves, mods, cheats, DLC. So a save moves over, the online identity does not. [R]
- The chat's "friend code" is a chat key, unrelated. [R]
- New options: `[Network]` in `mh4u-app.ini`, read/written at `app_native/settings_panel.cpp:1061-1078, 1109-1112`; rows via `MENU_ENTRY("multiplayer", ...)`, next to "Play online with" (~2808-2824). This UI is shared by Android and PC; only a file picker needs Java. [R]

## 5. Reusable pieces
| Need | Exists | Verdict |
|---|---|---|
| UDP/TCP sockets, poll, async DNS | `N/src/net/hubs.cpp` 201-306, 427-489 (RAII socket, poll/WSAPoll, getaddrinfo with timeout) | Reuse the pattern. File-local; lift only what soc needs |
| Plain HTTP | `N/src/net/lobby.cpp` | No TLS; not enough for an HTTPS NASC |
| TLS | No TLS library vendored. Android: `HttpURLConnection` (Updater.java), SSLSocket + JNI (`app_native/chat/chat_ws_android.cpp`). Windows: WinHTTP (`app_native/pc/pc_update.cpp:107-170`), already linked (`pc.cmake:69`) | A small host "HTTPS POST" callback over both avoids a dependency, unless legacy ciphers or a client cert rule it out |
| Crypto | AES-128, MD5 (`S/nwm/uds_crypto.h`), SHA-256/HMAC (`S/cfg/sha256.h`, `S/cecd/sha256.h`) | Enough for friend-code checksums; RC4 only if we write a friends NEX client |
| Permissions | INTERNET, network and Wi-Fi state in the manifest | Nothing to add |
| `mh4n/port/app/runtime_azahar/` | Glue for the older Azahar-core desktop build; Azahar source not included | Not an Internet path |

**Interference with Internet mode**
- netsync runs only among port peers in a room and is off by default (`N/src/platform/netsync_native.h`) [R]: no effect if no room is joined [I].
- Small-monster sync needs `LocalWirelessRole() != 0` (`mh4n/port/src/online.cpp:677-681`): inactive on Internet. [R]
- **Monster HP scaling is not gated on role.** Own factors apply to any hall quest (`online.cpp:972-985`). Large-monster factors default to 1.0, but Caravan quests in the hall default to x2.0 and are added to the hall list by default (131, 155). [R] Against stock 3DS players this could desync HP or offer quests they do not have. [I] Force both neutral in Internet mode.
- **Clock pauses drop connections.** Settings menu pauses when not in a room (`android_main.cpp:1327-1353`, `pc_main.cpp:1563-1575`), PauseInBackground (`android_main.cpp:1261-1277`), PC `--stall-pause` 100 ms (`pc_main.cpp:1375-1381`) [R]. An Internet session must count as "not alone". [I]
- The two modes cannot reach each other: rooms carry UDS frames, Internet mode uses UDP/NEX. [I]

## 6. Ranked gaps (sizes are rough estimates)
| # | Gap | Files | Size |
|---|---|---|---|
| 1 | frd:u game authentication: async NASC request, signal the event through `Kernel::Post`, return the token; same for the service locator; real PID, friend code, last-response and error-code answers | `S/frd/frd_u.cpp`, new `S/frd/nasc.cpp/.h`, test | 500-800 |
| 2 | soc:U host sockets behind an option, offline model stays the default: UDP first, non-blocking, poll thread, DNS worker, real GetHostId/GetNetworkOpt | new `S/soc/soc_host.cpp/.h`, `S/soc/soc_u.cpp`, test with loopback UDP | 700-1000 |
| 3 | HTTPS for NASC on Android and Windows | `app_native` host callback, JNI + WinHTTP | 200-400 |
| 4 | Identity: import or create the Pretendo identity, cfg answers if needed, settings rows, options, EN/ES text | `S/cfg/*`, `settings_panel.cpp`, `android_main.cpp`, `pc_main.cpp` | 300-500 |
| 5 | Internet-session guards: no clock pause, neutral HP and Caravan list | `android_main.cpp`, `pc_main.cpp`, `mh4n/port/src/online.cpp` | 30-80 |
| 6 | Truthful ac:u status and error code | `S/ac/ac.cpp` | 50-100 |
| 7 | README (both languages), CHANGELOG, THIRD_PARTY | docs | small |
| - | Only if a trace shows need: ssl:C, live http:C, act:u tokens, boss, friends list/presence/invitations | - | 400+ each |

**Cheapest first step:** log-only run of a legal dump, choose Internet, read the "unimplemented" lines and the `--trace-svc` file. It fixes the real call order before any code is written. `mh4n/tools/find_services.py` lists the game's commands statically.

## 7. Risks and unknowns
| Question | Needs |
|---|---|
| Exact call order; whether PID 0 is rejected before call 0x28; whether ssl:C or act:u is used | Game dump and one trace |
| How a PID and NEX password can be obtained without the console's friends module; whether NASC needs a client certificate or signed device data | Pretendo and Azahar source, other agents |
| Whether Pretendo's servers run MH4U matchmaking today | Pretendo status, live test |
| One identity live on a 3DS and the port at once; account rules or bans | Pretendo rules; ask them |
| Peer-to-peer NAT traversal from phones and carrier NAT | Live test |
| PRUDP and poll timeouts follow the game clock; drift against real time | Live test |
| Online-only functions may run in the interpreter: slow, and absent if built without Python 3 | Check the missing-entries log |
| Game version, region and DLC must match the 3DS players | Live test |

## 8. Not checked
No build, tests or game run. Azahar and Pretendo sources, and upstream docs/CI, were not consulted. boss, nim, act and nwm handler bodies were skimmed, not read in full. Line numbers marked "~" are approximate. "No deliberate block" rests on keyword search, not on analysis of game code.
