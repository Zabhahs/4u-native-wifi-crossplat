# Azahar internet play with Pretendo: source-level implementation map (static reading, Azahar master 303e667, 2026-12-26)

## 1. Which services are involved and what do they really do

### Takeaway
The central fact: Azahar does NOT implement NASC, NEX account handling or game authentication in its HLE. It runs the real Nintendo `friends` (and `act`, `nim`, `boss`, `cecd`) system modules dumped from the user's console (LLE), and HLEs only what those modules and the game sit on (`http:C`, `soc:U`, `ac:u`, `cfg`). A recomp with no ARM system-module execution cannot copy this and must implement the friends-module behaviour itself.

### Cited Findings
- Setting `enable_required_online_lle_modules` (default false) loads real system modules from emulated NAND for entries flagged `is_online_recommended`; if loading fails it falls back to HLE. Function `AttemptLLE`, table `service_module_map`. Flagged true: ACT 0004013000003802, BOSS 0004013000003402, CECD 0004013000002602, FRD 0004013000003202, NIM 0004013000002C02. HTTP, SOC, SSL, AC, CFG, NDM, PTM, AM are flagged false (HLE). — [azahar core/hle/service/service.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/service.cpp)
- The option is force-enabled for eShop, System Settings, NNID Settings and the Nimbus title 000400000D40D200 (`HackType::ONLINE_LLE_REQUIRED`); for games such as MH4U the user must tick it. — [azahar common/hacks/hack_list.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/common/hacks/hack_list.cpp)
- HLE `frd:u`/`frd:a` command table: 0x0001 HasLoggedIn, 0x0002 IsOnline, 0x0003 Login, 0x0005 GetMyFriendKey, 0x0006 GetMyPreference, 0x0007 GetMyProfile, 0x0008 GetMyPresence, 0x0009 GetMyScreenName, 0x000A GetMyMii, 0x000C GetMyPlayingGame, 0x000D GetMyFavoriteGame, 0x000F GetMyComment, 0x0011 GetFriendKeyList, 0x0015 GetFriendProfile, 0x0017 GetFriendAttributeFlags, 0x001C UnscrambleLocalFriendCode, 0x0023 GetLastResponseResult, 0x0032 SetClientSdkVersion have handlers. 0x0004 Logout, 0x0010 GetMyPassword, 0x0028 RequestGameAuthentication, 0x0029 GetGameAuthenticationData, 0x002A RequestServiceLocator, 0x002B GetServiceLocatorData, 0x002C DetectNatProperties, 0x002D GetNatProperties, 0x002E GetServerTimeInterval, 0x001E UpdateGameMode are `nullptr`. — [azahar core/hle/service/frd/frd_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/frd/frd_u.cpp), [azahar core/hle/service/frd/frd_a.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/frd/frd_a.cpp)
- HLE FRD handlers are stubs: `Login` only signals the event after 500 ms and sets `logged_in`; `HasLoggedIn`/`IsOnline` return that flag; `GetFriendKeyList` returns 0 friends; `SetClientSdkVersion` returns success. — [azahar core/hle/service/frd/frd.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/frd/frd.cpp)
- Request formats from libctru: RequestGameAuthentication (header 0x280244) takes serverId u32, ingame screen name (6 words, UTF-16), SDK major, SDK minor, process id, completion event. GetGameAuthenticationData (0x290000) returns through a static buffer. GetMyPassword is 0x100040 (bufsize, static buffer out). — [libctru frd.c](https://github.com/devkitPro/libctru/blob/master/libctru/source/services/frd.c)
- `GameAuthenticationData` = {u32 nascResult; u32 httpStatusCode; char serverAddress[0x20]; u16 serverPort; u8 pad[6]; char authToken[0x100]; u64 serverTime}. `ServiceLocatorData` = {u32 nascResult; u32 httpStatusCode; char serviceHost[0x80]; char serviceToken[0x100]; u8 statusData; u8 pad[7]; u64 serverTime}. — [libctru frd.h (zlib-style, licence not verified here)](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/frd.h)
- `ac:u` HLE: `ConnectAsync` signals the event and marks connected; `GetStatus` (0x000C) returns STATUS_INTERNET; `GetWifiStatus` (0x000D) returns STATUS_CONNECTED_SLOT1; `GetConnectingProxyEnable` returns false; `IsConnected`, `RegisterDisconnectEvent`, `CloseAsync`, `GetInfraPriority`, `SetRequestEulaVersion`, `GetNZoneBeaconNotFoundEvent`, `SetClientVersion` implemented; `GetCurrentAPInfo`, `GetCurrentNZoneInfo`, `GetNZoneApNumService` are nullptr. No host connectivity check. — [azahar core/hle/service/ac/ac.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/ac/ac.cpp), [azahar core/hle/service/ac/ac_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/ac/ac_u.cpp)
- `ssl:C` HLE implements only Initialize (0x0001, stub) and GenerateRandomData (0x0011); every context/connection command is nullptr. — [azahar core/hle/service/ssl/ssl_c.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/ssl/ssl_c.cpp)
- `http:C` HLE is a real HTTP(S) client (cpp-httplib/OpenSSL). `Context::MakeRequest` applies URL replacement to the host, sends AsciiForm posts as application/x-www-form-urlencoded; `MakeRequestSSL` attaches the default client cert or a client-cert context and calls `enable_server_certificate_verification(false)` (root certs not implemented). — [azahar core/hle/service/http/http_c.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/http/http_c.cpp)
- ClCertA (the console-common client cert) is read from system archive 0004001B00010002 (`ctr-common-1-cert.bin`/`-key.bin`, AES keyslot 0x0D NormalKey), with a fallback embedded in the source (`ctr-common-1-cert.h`, `ctr-common-1-key.h`) if the file is missing (`HTTP_C::DecryptClCertA`). The function returns early if the keyslot key is absent. — [azahar core/hle/service/http/http_c.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/http/http_c.cpp)
- `act:u` HLE only has Initialize, GetErrorCode, GetAccountInfo handlers; AcquireNexServiceToken etc. are nullptr. — [azahar core/hle/service/act/act_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/act/act_u.cpp)
- `cfg` HLE serves console-unique data from dumps: `SecureInfoGetSerialNo`, `SecureInfoGetByte101`, `GetLocalFriendCodeSeed(Data)`, `GetConsoleUniqueId`, `GetMacAddress`. — [azahar core/hle/service/cfg/cfg.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/cfg/cfg.cpp)
- `fs:USER` GetProgramLaunchInfo reports media type SD to the `friends` process when the game is a game card, so friends does not add `romid` to NASC (comment: using a dump and the physical card online at the same time caused issues). — [azahar core/hle/service/fs/fs_user.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/fs/fs_user.cpp)

### Inferences
- Minimum frd surface a recomp HLE has to add on top of Azahar's HLE for a NEX game: RequestGameAuthentication (perform NASC LOGIN, fill result, signal event), GetGameAuthenticationData, GetMyPassword (NEX password), real GetMyFriendKey (principal id = NEX PID), GetMyProfile/ScreenName/Mii, Login/HasLoggedIn/IsOnline/Logout, GetLastResponseResult, SetClientSdkVersion; likely also RequestServiceLocator/GetServiceLocatorData, DetectNatProperties/GetNatProperties, GetServerTimeInterval, UpdateGameMode/UpdateGameModeDescription, notification commands 0x0020-0x0022. Which of these MH4U really calls must be found by reversing/tracing MH4U.
- The MH4U NEX auth server authenticates by PID and NEX password ([PretendoNetwork/monster-hunter-4-ultimate globals/accounts.go (AGPL-3.0)](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/6f00f93/globals/accounts.go) `AccountDetailsByPID` -> [PretendoNetwork/monster-hunter-4-ultimate globals/password_from_pid.go (AGPL-3.0)](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/6f00f93/globals/password_from_pid.go)), so the client needs the PID and password that NASC registration created.
- The real friends module also keeps a session with the Pretendo friends NEX server (presence, friend list). An HLE can probably stub this for gathering-hall matchmaking, but that is unverified.
- `nim`, `boss`, `cecd`, `act`, `am`, `ndm`, `ptm` are flagged or present for eShop, SpotPass, StreetPass and system titles; nothing found showing they are needed for a game's NEX matchmaking.

### Gaps
- Exact IPC call list of MH4U: not verified.
- Behaviour of the real friends module's internal commands (what it does between RequestGameAuthentication and the response) is closed source; not verified.
- Whether MH4U calls `ssl:C` or `http:C` itself (DLC/news): not verified.

## 2. How the NASC request is made and where identity data comes from

### Takeaway
The request is built by Nintendo's own friends module and sent through Azahar's HLE `http:C` with ClCertA; Azahar contains no NASC code. The wire format is best documented by Pretendo's server, which checks the console's LocalFriendCodeSeed_B certificate, serial, MAC OUI and uidhmac.

### Cited Findings
- Endpoint: POST https://nasc.nintendowifi.net/ac ; Pretendo replacement nasc.pretendo.cc/ac. All form fields use Nintendo base64: '+'->'.', '/'->'-', '='->'*'. Common fields: gameid (%08X game server id, also X-GameId header), sdkver, titleid, gamecd, gamever, mediatype, romid (cartridge only), makercd, unitcd, macadr, bssid, apinfo (e.g. 01:0000000000), fcdcert (LocalFriendCodeSeed_B), devname (UTF-16LE), servertype (L1 = production), fpdver, devtime (yymmddHHMMSS), lang, region, csnum (serial), action (LOGIN / SVCLOC / ...). — [PretendoNetwork/account src/types/services/nasc/ac-request-params.ts (AGPL-3.0)](https://github.com/PretendoNetwork/account/blob/fe57a1e/src/types/services/nasc/ac-request-params.ts), [PretendoNetwork/account src/services/nasc/routes/ac.ts (AGPL-3.0)](https://github.com/PretendoNetwork/account/blob/fe57a1e/src/services/nasc/routes/ac.ts)
- LOGIN registration adds passwd (16 chars) and ingamesn; LOGIN existing adds userid (NEX PID), uidhmac, ingamesn; SVCLOC adds userid, uidhmac, keyhash, svc. — [PretendoNetwork/account src/types/services/nasc/ac-request-params.ts (AGPL-3.0)](https://github.com/PretendoNetwork/account/blob/fe57a1e/src/types/services/nasc/ac-request-params.ts)
- LOGIN response: URL-encoded locator (ip:port), retry, returncd ('001'), token (112 random bytes, 1 h lifetime), datetime, each Nintendo-base64. — [PretendoNetwork/account src/services/nasc/routes/ac.ts (AGPL-3.0)](https://github.com/PretendoNetwork/account/blob/fe57a1e/src/services/nasc/routes/ac.ts)
- Server checks: valid NintendoCertificate from fcdcert (else 121), MAC with a Nintendo OUI, serial first letter in C,S,A,Y,Q,N, uidhmac match (122/153), device serial matches the one stored for that fcdcert (150), game server id matches (152). Registration of a new NEX account happens only when titleid is 0004013000003202 (friends module) with passwd and no pid/uidhmac. — [PretendoNetwork/account src/middleware/nasc.ts (AGPL-3.0)](https://github.com/PretendoNetwork/account/blob/fe57a1e/src/middleware/nasc.ts)
- Local file paths: `nand/rw/sys/SecureInfo_A`, `nand/rw/sys/LocalFriendCodeSeed_B`, `nand/private/movable.sed`, `sysdata/otp.bin` (OTP gives the CTCert); functions `GetSecureInfoAPath`, `GetLocalFriendCodeSeedBPath`, `GetOTPPath`, `GetMovablePath`, `LoadOTP`, with RSA/ECC signature verification. — [azahar core/hw/unique_data.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hw/unique_data.cpp)
- Azahar Artic Setup Tool (homebrew on a real 3DS, needs Luma3DS 13.3.1+) installs system files and copies console-unique data for online features. — [ArticSetupTool README](https://github.com/azahar-emu/ArticSetupTool/blob/master/README.md)
- It transfers SecureInfo (C then A, B variants), LocalFriendCodeSeed, movable.sed from CTRNAND, otp.bin from /luma/backups/<deviceID>/, console ID + random, and the Wi-Fi MAC. — [ArticSetupTool plugin/sources/ArticFunctions.cpp (MIT)](https://github.com/azahar-emu/ArticSetupTool/blob/f42b381/plugin/sources/ArticFunctions.cpp)
- Azahar stores the received data, saves the MAC into cfg and the shared page, and aborts setup if CTCert, movable, SecureInfo or LFCS is invalid. — [azahar core/loader/artic.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/loader/artic.cpp)
- Without a setup, `cfg` generates a random MAC (`GenerateRandomMAC`, `GetMacAddress`). — [azahar core/hle/service/cfg/cfg.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/cfg/cfg.cpp)
- A community guide states Artic Setup Tool does not copy your account or save data. — [Pretendo on Azahar gist](https://gist.github.com/Tsumuri-u/41a76beb24c8de4f4f5d0c0b55c3fb26) (the gist also has users check their new friends profile; the no-account-copy statement was in a search summary of guides, treat as weakly sourced)

### Inferences
- A recomp needs from the user's console: LocalFriendCodeSeed_B, SecureInfo (serial), MAC, plus a NEX PID + password + uidhmac. ClCertA is common to all consoles (key material is Nintendo's; redistributing it in the PR is a legal question even though Azahar embeds it).
- PID/password/uidhmac live in the friends module's account save on the real console; the recomp must either import them (dump of the friends savedata / FRD_A or Nimbus-style tool) or register a new NEX account through NASC as a friends-module impersonator (titleid 0004013000003202). Registering gives a different PID/friend code from the stock 3DS; Pretendo's middleware allows several linked PIDs per device.
- If the same identity (same fcdcert or PID) is used by the recomp and by one of the brothers' 3DS simultaneously, expect conflicts. Each player should use their own console's dump.

### Gaps
- User-Agent string (3DS friends uses 'CTR FPD/xxxx') and exact HTTP headers: not verified in any source read (only the type comment says fpdver is also in the user agent and X-GameId exists).
- uidhmac derivation and the friends save file layout that stores PID/password: not verified.
- Whether Azahar's Artic Setup copies the friends system savedata: no evidence found in the files read.

## 3. How Pretendo vs Nintendo URLs are selected

### Takeaway
Two mechanisms: Nimbus (run inside Azahar) switches the friend account between Nintendo (1) and Pretendo (2), and URL redirection is done by regex host replacement in HLE `http:C`, plus Luma-style IPS patches applied to LLE system modules.

### Cited Findings
- Nimbus `handleAzahar` detects Azahar via svcGetSystemInfo(0x20000,0)==2 and, for account 2, registers replacements `nintendowifi\\.net`, `nintendo\\.net`, `pokemon-gl\\.com` -> `pretendo.cc`; unregisters them for Nintendo. — [nimbus app/source/states/MainUI.cpp (GPL-3.0)](https://github.com/PretendoNetwork/nimbus/blob/6876a1f/app/source/states/MainUI.cpp)
- Custom http:C commands 0x0C00 RegisterURLReplacement and 0x0C01 Unregister; rules persist in `<sysdata>/http_hle_replace_rules.txt` (alternating pattern/replacement lines), applied to the URL host by `URLReplacer::Apply`, warning logged. — [azahar core/hle/service/http/http_c.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/http/http_c.cpp), [nimbus app/source/sysmodules/httpc.cpp (GPL-3.0)](https://github.com/PretendoNetwork/nimbus/blob/6876a1f/app/source/sysmodules/httpc.cpp)
- LLE system modules get IPS patches from `sdmc/luma/sysmodules/<titleid>.ips` — [azahar core/file_sys/ncch_container.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/file_sys/ncch_container.cpp)
- Nimbus friends patch overwrites the NASC URL with https://nasc.pretendo.cc/ac/ (comment calls it the test-env URL); separate act, http, socket, ssl, miiverse patches exist. The http patch hooks frd to get the NASC environment; the socket patch rewrites hostnames in gethostbyname/getaddrinfo. — [nimbus patches/friends/src/nasc_url.s (GPL-3.0)](https://github.com/PretendoNetwork/nimbus/blob/6876a1f/patches/friends/src/nasc_url.s), [nimbus patches/http/src/frdu.s (GPL-3.0)](https://github.com/PretendoNetwork/nimbus/blob/6876a1f/patches/http/src/frdu.s), [nimbus patches/socket/src/main.s (GPL-3.0)](https://github.com/PretendoNetwork/nimbus/blob/6876a1f/patches/socket/src/main.s)
- User steps: enable New 3DS mode, LLE applets, required online LLE modules; Set Up System Files via Artic (old 3DS and New 3DS passes); install nimbus.cia; copy `luma` folder to sdmc; run Nimbus and pick Pretendo; create a Mii; check friends list is online. — [Pretendo on Azahar gist](https://gist.github.com/Tsumuri-u/41a76beb24c8de4f4f5d0c0b55c3fb26)
- Official page https://pretendo.network/docs/install/azahar exists but returned HTTP 403 to fetch; its text is not verified. Citra is not supported by Pretendo's docs (per search summary). — [search result](https://pretendo.network/docs/install/citra)

### Inferences
- A recomp can skip Nimbus and Luma entirely: hardcode (or make configurable) the NASC URL to https://nasc.pretendo.cc/ac in its own frd HLE and replace nintendowifi.net -> pretendo.cc in http/soc name resolution.
- Azahar's HLE http disables server verification; a new implementation should verify TLS against the host CA store instead where Pretendo's certificate chain permits (not verified which CA Pretendo uses for nasc).

### Gaps
- Contents of the Nimbus ssl patch and act patch beyond file names: not analysed (ssl has no .s source in the clone).

## 4. Pull requests that added this, with listed limitations

### Takeaway
The core pieces are azahar PR #660 (LLE online modules), #1842/#1847 (CECD/BOSS) and #2234 (HTTP URL replacement, June 2026) with nimbus PR #88. None lists formal limitations.

### Cited Findings
- PR #660 'Add enable required LLE modules for online features option and other improvements' (PabloMK7), merged 2025-03-13 (d5745ca, 58b2ebd); also AM async, MAC setting, console ID save, SOC disconnect crash fix, key init for console-unique files. No known bugs listed. — [PR #660](https://github.com/azahar-emu/azahar/pull/660)
- PR #1842 enables LLE CECD and BOSS with online modules (merged 2026-03-07) for SpotPass/StreetPass; an edit note says BOSS was reverted in #1847. — [PR #1842](https://github.com/azahar-emu/azahar/pull/1842). Conflict: master 303e667 has BOSS flagged true again — [azahar core/hle/service/service.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/service.cpp)
- PR #2234 'Fix HTTPC post behaviour and add URL replacement feature' (PabloMK7), merged 2026-06-24 (32fd435), milestone 2126.0; needed for Pretendo with HTTP HLE; also fixes GetRequestState with pending post data (Miiverse upload). — [PR #2234](https://github.com/azahar-emu/azahar/pull/2234)
- Companion nimbus PR #88 adds Azahar HLE URL replacement support. — [nimbus PR #88](https://github.com/PretendoNetwork/nimbus/pull/88)
- Release 2125.0-rc1 notes: NetPass needs the online LLE option plus BOSS LLE; BOSS LLE can stop HOME menu opening. — [2125.0-rc1](https://github.com/azahar-emu/azahar/releases/tag/2125.0-rc1) (via search summary)

### Inferences
- Online support predates Azahar in PabloMK7's Citra fork lineage; the initial Azahar release (2120) already contained it.

### Gaps
- Original Citra-fork / Lime3DS PRs that first added Artic Base and online LLE were not located or read: not verified.
- PR diffs and review comment bodies not read.

## 5. Artic Base and Artic Setup: are they required?

### Takeaway
Artic Setup is a one-time provisioning step (system files plus console-unique data); Artic Base streams a game from a real console. Neither carries online traffic.

### Cited Findings
- Artic Setup Tool runs on a real 3DS, installs system files (System Settings, NIM update) and copies console-unique data 'to enable online features'; used via File -> Set Up System Files. — [README](https://github.com/azahar-emu/ArticSetupTool/blob/master/README.md)
- `Apploader_Artic` reads the game's code and other data over the Artic protocol from the console (`Process_ReadCode` etc.) — [azahar core/loader/artic.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/loader/artic.cpp); client in [azahar network/artic_base/artic_base_client.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/network/artic_base/artic_base_client.cpp)
- Guide: after setup the 3DS can be turned off. — [gist](https://gist.github.com/Tsumuri-u/41a76beb24c8de4f4f5d0c0b55c3fb26)

### Inferences
- For the recomp: no Artic protocol port needed. An equivalent one-time import (files dumped with GodMode9, or reuse of an Azahar user folder's nand/sysdata) is enough.

### Gaps
- ArticBaseServer repo was not read; whether users can dump the same files purely with GodMode9 and place them by hand is implied by the file paths but not verified against a guide.

## 6. Does NEX P2P work, what soc:U needed, and MH4U reports

### Takeaway
Azahar does nothing special for NEX P2P: NAT traversal is done by the game's own NEX library over ordinary UDP sockets, and `soc:U` is a passthrough to host sockets (no UPnP, no relay). MH4U on Azahar+Pretendo has both success and failure reports, and Pretendo itself lists Gathering Hall instability.

### Cited Findings
- `soc:U` handlers: 0x01 InitializeSockets, 0x02 Socket (AF_INET; TCP/UDP; protocol 0 only; disables UDP connreset on Windows), 0x03-0x06 Listen/Accept/Bind/Connect, 0x07-0x0A recvfrom/recv/sendto, 0x0B Close, 0x0C Shutdown, 0x0D-0x10 name resolution, 0x11/0x12 Get/SetSockOpt, 0x13 Fcntl, 0x14 Poll, 0x16 GetHostId, 0x17/0x18 sock/peer name, 0x19 ShutdownSockets, 0x1A GetNetworkOpt, 0x20 SendToMultiple, 0x21 CloseSockets, 0x23 AddGlobalSocket; ICMP* and GetResolverInfo are nullptr. — [azahar core/hle/service/soc/soc_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/soc/soc_u.cpp)
- `Bind` passes the guest address/port straight to host bind (no port remap). `GetHostId` returns the default interface's IP (`GetDefaultInterfaceInfo`). GetNetworkOpt NETOPT_IP_INFO returns real interface info; NETOPT_MAC_ADDRESS returns zeros. — [azahar core/hle/service/soc/soc_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/soc/soc_u.cpp)
- Quirks to port: 3DS constants for domain/type/errno/sockopt translation table; pollfd event bits differ (POLLRDBAND used as POLLPRI; libctru POLLWRBAND/WRNORM bug workaround in `CTRPollFD::Events::TranslateToPlatform`); MSG flags translated, custom DONTWAIT emulated on Windows; blocking recv done async with a 100 ms poll loop (`RecvBusyWaitForEvent`) so shutdown() unblocks it; Fcntl O_NONBLOCK = 4. — [azahar core/hle/service/soc/soc_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/soc/soc_u.cpp)
- No UPnP/miniupnp references found by grep in src/core, src/common, src/network or externals CMake. — [azahar core/hle/service/soc/soc_u.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/soc/soc_u.cpp)
- Azahar's `src/network` rooms (room.cpp/room_member.cpp) are for local wireless (nwm::UDS) emulation, separate from NEX internet play. — [azahar core/hle/service/nwm/nwm_uds.cpp (GPL-2.0-or-later)](https://github.com/azahar-emu/azahar/blob/303e667/src/core/hle/service/nwm/nwm_uds.cpp)
- Pretendo MH4U server: NEX 3.6.1, access key d44c6198, PRUDP, common matchmaking + matchmake-extension protocols. — [PretendoNetwork/monster-hunter-4-ultimate nex/authentication.go (AGPL-3.0)](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/6f00f93/nex/authentication.go), [PretendoNetwork/monster-hunter-4-ultimate nex/register_common_secure_server_protocols.go (AGPL-3.0)](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/6f00f93/nex/register_common_secure_server_protocols.go)
- Success: compatibility-list comment (2025-03-30) reports playing MH4U online with Pretendo with no problems. — [compat #14](https://github.com/azahar-emu/compatibility-list/issues/14)
- Failure: issue #2226 (2026-06-19, build 2125.1.2, Steam Deck): connects, crashes on creating/joining a gathering hall; auto-closed stale 2026-09-28 without diagnosis. — [#2226](https://github.com/azahar-emu/azahar/issues/2226)
- Pretendo forum: Gathering Hall anomalies for MH4U/MH4G (connection issues, joining the wrong room), pointing to server issue #3. — [forum 29521](https://forum.pretendo.network/t/gathering-hall-instability-monster-hunter-4-generations-monster-hunter-4-ultimate/29521) (read via search summary only; direct fetch 403)
- Related: duplicated/disappearing lobbies reported in nex-protocols-common-go. — [issue #71](https://github.com/PretendoNetwork/nex-protocols-common-go/issues/71) (search summary)

### Inferences
- P2P between recomp and stock 3DS should work at the socket level if the HLE passes UDP through faithfully (same bound port for NAT check and peer traffic, correct source address in recvfrom, non-blocking/poll). Android/PC behind symmetric or carrier-grade NAT may fail; not Azahar-specific.
- Server-side hall bugs may affect any client, so test stock-3DS-to-stock-3DS as a baseline.

### Gaps
- No report found explicitly confirming MH4U Azahar <-> stock 3DS in one hall: not verified.
- Whether MH4U online requires matching game/update versions between emulator and console: one search summary mentions USA v1.3 / EUR v1.1 working; primary source not identified, not verified.
