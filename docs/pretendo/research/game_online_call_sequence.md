# MH4U Internet mode: OS service calls (static analysis)

Date 2026-12-28. Static only: no game binary, no trace, no server contacted.

## 0. Sources and limits

- **The decompilation holds no answer.** `mh4u-decomp` (74b99fc) works on `eur` update v1.1; `usa` is the v1.0 cartridge and "paused" (`README.md`, table). A grep for `frd:u|ac:u|soc:U|ssl:C|http:C|nn::friends|nn::socket|SendSyncRequest` finds 0 files. The network block 0x00486160-0x0055E8C8 (3,784 functions, EUR addresses) is only located, not decompiled (`notes/SPLITS.md:81-101`).
- **Better source found.** The port's upstream repo publishes the output of `find_services.py` on the real **USA v1.3.0** code: `CompaLarios18/MH4UltimateDC`, branch `native`, 4115c4e. Below: **SC** = `docs/research/service-commands.md`, **SS** = `docs/research/system-services.md`, **KC** = `docs/research/kernel-census.md`. They give every IPC header the game's code can send, handle globals, and IPC counts of offline and local-hall runs. We did not re-run the tool; these pages are its published result.
- **What stays inferred:** SC lists commands, not call order or arguments. No source we have shows the order for Internet mode.

Tags: **[S]** read in source or in the published analysis of the binary; **[I]** inferred. *Confirmed in assembly*: nothing by us. Layouts tagged [S-lib] come from libctru b6a1487 `source/services/*.c`; they are the public interface, not a reading of this game's code. Shorthand: `AZ/` = azahar 303e667 `src/core/hle/service/`, `S/` = `mh4n/native/src/services/`.

**Linked libraries [S]** (`mh4u-decomp/SPEC.md:34`, EUR 1.1): CTR SDK 9.11.0, `NEX_3_6_1`, `NEX_MM_3_6_1` (matchmaking), `PIA_3_9_1`. No other NEX add-on is listed, so no DataStore or Ranking client is expected [I]. The Pretendo server registers only Secure, NATTraversal, MatchMaking, MatchMakingExt and MatchmakeExtension (`nex/register_common_secure_server_protocols.go:22-49`) [S].

## 1. The closed set of commands

Anything not listed is not sent by the game (SC; static, one request function per header unless noted).

| Service (handle global) | Commands present in the game [S] | Notably absent [S] |
|---|---|---|
| `ac:u` (0x010588ac, opened 0x00473e14) | 01 CreateDefaultConfig, 04 ConnectAsync, 05 GetConnectResult, 08 CloseAsync, 09 GetCloseResult, 0A GetLastErrorCode, 0D GetWifiStatus, 11 GetNZoneApNumService, 13 (0x00130042, unnamed), 24 AddDenyApType, 27 GetInfraPriority, 2D SetRequestEulaVersion, 30 RegisterDisconnectEvent, 3E IsConnected, 40 SetClientVersion | GetStatus 0C, CancelConnectAsync 07, GetCurrentAPInfo 0E |
| `frd:u` (0x01057d84, opened 0x005771b4) | 01 HasLoggedIn, 03 Login, 04 Logout, 05 GetMyFriendKey, 08 GetMyPresence, 10 GetMyPassword, 11 GetFriendKeyList, 12 GetFriendPresence, 13 GetFriendScreenName, 17 GetFriendAttributeFlags, 1C UnscrambleLocalFriendCode, 1E UpdateGameMode, 20 AttachToEventNotification, 22 GetEventNotification, 23 GetLastResponseResult, 27 ResultToErrorCode, 28 RequestGameAuthentication, 29 GetGameAuthenticationData, 2A RequestServiceLocator, 2B GetServiceLocatorData, 32 SetClientSdkVersion, 33 GetMyApproachContext, 34 AddFriendWithApproach | IsOnline 02, **DetectNatProperties 2C / GetNatProperties 2D**, GetServerTimeInterval 2E, GetMyScreenName 09, GetMyMii 0A, GetMyProfile 07, SetNotificationMask 21, SendInvitation 1F |
| `soc:U` (0x01065314, opened 0x005749c4; plus a pool of per-thread sessions at [0x01117a08]+8) | see section 4 | listen, accept, **connect**, getaddrinfo, getnameinfo, getsockopt, getpeername |
| `ndm:u` (0x01064bb8) | 01 EnterExclusiveState, 02 LeaveExclusiveState, 06 SuspendDaemons, 07 ResumeDaemons, 14 OverrideDefaultDaemons | - |
| `act:u` (0x01057c60) | 01 Initialize, 02 GetErrorCode, 06 GetAccountInfo | AcquireNexServiceToken 12, GetNexServiceToken 13 |
| `http:C` | 21 commands, section 5 | - |
| `cfg:*` | 01 GetConfigInfoBlk2, 02 SecureInfoGetRegion, 03 GenHashConsoleUnique | serial and LocalFriendCodeSeed reads |
| `ssl:C` | **no request site** | everything |

So the game's NEX login takes its credentials from frd:u, not act:u: there is no act NEX-token command in the code [S for the absence, I for the conclusion].

## 2. Ordered sequence for Internet mode

**The order is [I]**, from what each command needs as input. The existence of each command is [S]. Reply word N means command buffer word N; word 1 is always the result.

| # | Call (header) | Inputs | Reply the caller needs | Wait / error path |
|---|---|---|---|---|
| 0 (boot) | frd SetClientSdkVersion 0x00320042 | w1 SDK version, w2 = 0x20, w3 PID | result | **Observed [S]:** once per run in the offline and local-hall runs, with GetMyPresence 0x00080000 once (KC section 5) |
| 1 | ndm EnterExclusiveState 0x00010042, SuspendDaemons 0x00060040 | state (infrastructure = 1 in libctru `ndm.h`), PID; daemon mask | result | Seen in local-hall runs (11 and 2 calls, KC); use in Internet mode [I] |
| 2 | ac CreateDefaultConfig 0x00010000, then SetRequestEulaVersion 0x002D0082, AddDenyApType 0x00240042 | 0x200-byte config | static buffer 0: config, 0x200 bytes | - |
| 3 | ac ConnectAsync 0x00040006 | w1-2 PID, w3-4 **event**, w5-6 config (0x200) | result | waits on that event, then GetConnectResult 0x00050002 = 0. On failure GetLastErrorCode 0x000A0000: w2 = code shown to the player |
| 4 | ac GetWifiStatus 0x000D0000, IsConnected 0x003E0042, RegisterDisconnectEvent 0x00300004 | PID; a disconnect **event** | w2 = status / bool | the event is the "connection lost" signal; must fire on real loss only |
| 5 | frd HasLoggedIn 0x00010000, else Login 0x00030002 | w1 = 0, w2 **event** | w2 bool | event, then GetLastResponseResult 0x00230000 (w1 = login outcome), ResultToErrorCode 0x00270040 (w2 = error code) |
| 6 | frd GetMyFriendKey 0x00050000 | - | **w2 = principal ID**, w3 pad, w4-5 friend code | PID 0 cannot log in to NEX |
| 7 | frd GetMyPassword 0x00100040 | w1 buffer size | static buffer 0: NEX password, NUL-terminated ASCII | - |
| 8 | frd RequestGameAuthentication **0x00280244** | w1 game server ID, w2-7 in-game name (UTF-16, 24 bytes), w8 / w9 SDK major / minor, w10 = 0x20, w11 PID, w12 = 0, w13 **event** | result = "request accepted" | event when NASC has answered; outcome via 0x23 and the 0x29 fields |
| 9 | frd GetGameAuthenticationData **0x00290000** | - | static buffer 0, 0x138 bytes (section 3) | `nascResult`, `httpStatusCode` |
| 10 | soc InitializeSockets 0x00010044 | w1 shared size, PID, shared-memory handle | result | may come earlier; only before 11 |
| 11 | NEX auth server: socket, bind, fcntl, sendto / recvfrom | section 4 | - | PRUDP retransmission, on the game clock |
| 12 | RMC LoginEx with PID, token; Kerberos ticket decrypted with the password; then secure server | server gives `prudps` host:port, CID 1, PID 2 (`nex/register_common_authentication_server_protocols.go:19-31`) | - | an unknown or expired token gives TokenExpired (`nex-protocols-common-go/globals/authentication.go:71-75`) |
| 13 | NAT check, SecureConnection::Register with station URLs | gethostid, getsockname, gethostbyname | public URL | section 4 |
| 14 | Hall create / browse / join: MatchmakeExtension, MatchMaking RMC. Optional frd 0x11, 0x12, 0x13, 0x1E | - | - | section 6 |
| 15 | NATTraversal RequestProbeInitiationExt; PIA probes, then station connection, peer to peer on UDP | peer IP:port | - | PIA time-outs unknown |
| Leave | socket close, soc ShutdownSockets 0x00190000, frd Logout 0x00040000 (maybe), ac CloseAsync 0x00080004 + **event** + GetCloseResult, ndm Resume / Leave | - | - | - |

Notes
- **SDK version gate:** 3dbrew says RequestGameAuthentication fails with 0xC8A0C7F0 if the client SDK version is below 0x03010000 (search extract; the page itself answered 403) [S, secondary]. The game's FS version word is 0x090B00C8 = 9.11.200 (SS), so frd likely gets the same value [I].
- **Order of 6, 7 and 8 is free** for the port: answer all of them correctly at any time after Login.
- The port's `hooks.cpp:3503-3505` says the DLC menu's online step is RequestGameAuthentication. There is one request function for it in the code (SC), so hall and DLC menu share it [S]; that the hall uses it is [I], but no other source of a server address exists in the command set.

## 3. GameAuthenticationData (0x29) to NEX connection

Size 0x138. Layout: libctru `include/3ds/services/frd.h:127-136` [S-lib]; offsets computed. Azahar has no handler (`AZ/frd/frd_u.cpp`: nullptr).

| Offset | Size | Field | Fill from NASC reply |
|---|---|---|---|
| 0x000 | u32 | nascResult | `returncd`; success `001` for LOGIN. The integer encoding (1 or 0) is **not verified** |
| 0x004 | u32 | httpStatusCode | 200 |
| 0x008 | char[0x20] | serverAddress | `locator` before `:` (Pretendo sends `ip:port`, `account/src/services/nasc/routes/ac.ts:97`) |
| 0x028 | u16 | serverPort | `locator` after `:`; little-endian integer [I] |
| 0x02A | 6 | padding | 0 |
| 0x030 | char[0x100] | authToken | `token`, NUL-terminated |
| 0x130 | u64 | serverTime | `datetime` as NEX DateTime: sec \| min<<6 \| hour<<12 \| day<<17 \| month<<22 \| year<<26 (`NEX-Common-Types.md:65-74`) |

ServiceLocatorData (0x2B), for the DLC menu: size 0x198; nascResult 0x000, httpStatusCode 0x004, serviceHost[0x80] 0x008, serviceToken[0x100] 0x088, statusData u8 0x188, serverTime 0x190. Here success is `007`, not `001` (`ac.ts:132`).

**Do not base64-decode the token [I, strong].** Pretendo stores SHA-256 of the *encoded* text (`ac.ts:80-83`) and later hashes exactly the string the client sent (`exchange-nex-token-for-user-data.ts:14-16`). A decoded or re-encoded token would never match. The text uses `.-*` for `+/=` and is 152 characters long (112 bytes), so it fits. Decode the other fields; undo only the URL form encoding on `token`.

**How the game uses it**
- Address and port: UDP target of the NEX authentication server [I].
- User name: the principal ID as a decimal string; Kerberos key = password MD5-hashed `65000 + pid % 1024` times (`Kerberos-Authentication.md`, Key Derivation) [S for the protocol]. This runs inside the game's own NEX code. The port only supplies PID and password, unhashed.
- Token: in the LoginEx extra data. Pretendo accepts type `AccountExtraInfo` ("3DS") or `AuthenticationInfo` ("3DS / Wii U") (`authentication.go:47-59`) [S]; which one this game sends is unknown and does not matter for the port.
- PID source: GetMyFriendKey is the only command in the set that returns the user's own PID [S by elimination]. Password source: GetMyPassword, likewise.
- The three must belong together: the PID behind the token must equal the login PID (`authentication.go:94`), and the password must be the one the account server stores for it.
- The game server ID passed in w1 should be `0x0011D701` (the server validates `0011D701`; NASC answers 152 on a mismatch, `ac.ts:40-50`) [I]. Pass on the value the game gives; do not hard-code it.

## 4. soc:U

Used by the game [S, SC]: 01 InitializeSockets, 02 socket, 05 bind, 07 recvfrom_other, 08 recvfrom, 09 sendto_other, 0A sendto, 0B close, 0C shutdown, 0D gethostbyname, 12 setsockopt, 13 fcntl, 14 poll, 16 gethostid, 17 getsockname, 19 ShutdownSockets, 1A GetNetworkOpt, 0x20 (0x00200146, SendToMultiple in `AZ/soc/soc_u.cpp:2156,2265`). In SC the entries 05-0D, 14 and 20 are "inferred" as to service, because their handle comes from the per-thread pool.

- **UDP only [I, strong].** No connect, listen or accept exists in the code, so there is no TCP client or server.
- **Non-blocking:** fcntl 0x001300C2, command 4 = F_SETFL, 3 = F_GETFL, flag **4** = O_NONBLOCK (`AZ/soc/soc_u.cpp:905-938`). EAGAIN must come back as the 3DS error number, negated, in word 2 while word 1 = 0.
- **Large and small paths:** libctru uses 07 / 09 (mapped buffer) from 0x2000 bytes, 08 / 0A (static buffer) below (`soc_recvfrom.c`, end). NEX and PIA datagrams should use 08 / 0A [I]; support both.
- **SendToMultiple:** one payload, `total address length / address length` destinations, sent in turn (`AZ/soc/soc_u.cpp:2156-2188`). Likely PIA's send to all hall members [I]. It must work on the host-socket path; the port's offline version exists at `S/soc/soc_u.cpp:914`.
- **Per-thread sessions:** several threads use soc:U at once, each on its own session, after one InitializeSockets. Key state by process, not session, and let one thread wait in recvfrom or poll while another sends. The port already shares sockets between sessions and allows 18 (`S/soc/soc_u.cpp:1451-1453`).
- **Local IP for the station URL:** candidates in the code are gethostid 0x00160000 (w2 = IPv4, network byte order in memory), GetNetworkOpt 0x001A00C0 (level 0xFFFE, option 0x4003 IP_INFO = address, netmask, broadcast, 12 bytes; `AZ/soc/soc_u.h:67-71`) and getsockname. Which one feeds the URL is unknown. **All three must give the real LAN address.** Today the port answers 0 for gethostid (`S/soc/soc_u.cpp:1351`). The local URL matters for two consoles behind one router; without any local URL the server rejects Register (`nex-protocols-common-go/secure-connection/register.go:47-62`).
- **getsockname** must return the real bound port after `bind` to port 0; NAT mapping only holds if peers are reached from that same host socket. Never open a new host socket per destination.
- **NAT check is done by the game itself [I, strong]:** frd's NAT commands are absent. NEX uses `nncs1/nncs2.app.nintendowifi.net`, UDP 10025 and 10125, 16-byte big-endian messages, replies from another IP or port included (`NAT-Check-Server.md`). So recvfrom must accept datagrams from unknown sources (never `connect()` the host socket).
- **DNS rewrite is required in gethostbyname:** Nimbus patches the socket module to turn exactly those two names into `nncs1/nncs2.app.pretendo.cc` (`nimbus/patches/socket/src/main.s`, strings at the end). Nothing else is rewritten there.
- **Ports and setsockopt options:** not determinable without the binary. The known option map is `AZ/soc/soc_u.cpp:301-321`; no getsockopt is ever used.

## 5. ssl:C and http:C

- **ssl:C: not used by the game [S].** No request site in SC; no session in SS.
- **http:C: present, not needed for the hall [I].** The set is a full HTTPS download client: Initialize, CreateContext, BeginRequestAsync, AddRequestHeader, SendPostDataRaw, ReceiveData(Timeout), GetResponseHeader, GetResponseStatusCodeTimeout, AddDefaultCert, SetClientCertDefault, SetProxyDefault, GetSSLError, Finalize and others (SC). Together with RequestServiceLocator it fits the title screen's DLC menu. The hall path has another full transport (NEX on UDP), and Pretendo's server for this game needs no HTTP.
- NASC's HTTPS request is made by the console's friends module, not by the game. In the port, the frd:u implementation must make it.

## 6. Friends calls and the friends server

- **A friends-server NEX session is not required for login or matchmaking [I, strong].** The game server checks only token, PID and access level (`authentication.go:42-102`). Friend lists used for friend-only halls are fetched server-side (`GetUserFriendPIDs`, `register_common_secure_server_protocols.go:33`).
- **frd Login must still look successful** (event signalled, HasLoggedIn = 1, 0x23 = 0). On a console that login is the friends-server session; the game cannot see the difference.
- Presence and friend calls exist (UpdateGameMode 0x1E, 0x11, 0x12, 0x13, 0x20, 0x22, 0x33, 0x34). Safe answers for hall play: 0 friends, accept 0x1E, keep the 0x20 event and never signal it, 0x22 returns 0 events. Lost: friends' halls, "friend is playing", adding friends in a hall.
- Local halls already call GetMyFriendKey and UnscrambleLocalFriendCode 11 times each per run (KC section 5) [S]. A real PID here therefore also reaches local play; keep zeros when Internet mode is off, or check that local rooms accept it.

## 7. Consequences for the port

Commands the game's code contains that the port has no handler for (script over SC and the `Register(...)` lines). They get result 0 with stale output words (`mh4n/native/src/ipc/service.cpp:51-66`):

- **frd:u, needed:** 0x10 GetMyPassword, 0x28, 0x29, 0x27 ResultToErrorCode, 0x04 Logout. Existing 0x05 must return the real PID; 0x23 the real last result.
- **frd:u, harmless answer needed:** 0x12, 0x13, 0x1E, 0x20, 0x22 (count must be written as 0), 0x33, 0x34; 0x2A / 0x2B only for the DLC menu.
- **ac:u:** 0x0A GetLastErrorCode (write w2 = 0), 0x24 AddDenyApType (echo the config buffer), 0x11, 0x13 (unnamed).
- **soc:U, http:C, ndm:u, act:u:** every command has a handler; soc needs real sockets behind the 18 above, not new commands.

This corrects `recomp_gap_analysis.md`: ac GetStatus and frd's NAT, screen-name, Mii and server-time commands are never sent, so they need no work.

## 8. Not determined, and the cheapest way to settle it

One run answers most rows: the port's runner with the owner's dump, `--trace-ipc FILE --trace-ipc-full --trace-svc FILE` (`mh4n/native/src/ipc/trace.cpp:48-51`, `src/runtime/options.cpp:14`), choosing the Internet option. **Those files will hold the PID, password and token once real ones are supplied: never commit or share them.** The offline part (rows 1-3) needs no account.

| # | Unknown | Cheapest check |
|---|---|---|
| 1 | True order of ac / ndm / frd / soc calls; what happens before 0x28 | Trace as is, up to the first unanswered call (likely 0x28). Then add a fake 0x28 / 0x29 reply that points to a local UDP listener, and trace on |
| 2 | Arguments: game server ID, SDK bytes, buffer size given to 0x29 and 0x10, in-game name | same trace, request words of 0x10, 0x28, 0x29 |
| 3 | Whether GetLastResponseResult or `nascResult` decides success, and its success value | replay the fake 0x29 with nascResult 0, then 1 |
| 4 | Event wait time-outs for ac, Login and 0x28 | `--trace-svc`: WaitSynchronization1 (0x24) time-out on those handles |
| 5 | setsockopt options, bind port, local-IP source, poll or non-blocking use | trace of soc:U 05, 12, 13, 14, 16, 17, 1A |
| 6 | Names given to gethostbyname | trace of 0x0D with `--trace-ipc-full`, or strings of the owner's `code.bin` for `nncs` |
| 7 | Exact callers of each request function (hall or DLC) | re-run `mh4n/tools/find_services.py --detail` on the owner's dump: about a minute, no play needed; its `callers` column gives the call graph, and the arguments follow from a Ghidra export of those functions |
| 8 | PRUDP version, PIA time-outs, extra-data type | UDP capture to the local listener for PRUDP; a real session for PIA |
| 9 | What 0x00130042 on ac:u does | the trace shows whether it is ever sent; ignore it otherwise |

**Recommended first step:** row 7, then row 1. Both need only the owner's own dump and no server.
