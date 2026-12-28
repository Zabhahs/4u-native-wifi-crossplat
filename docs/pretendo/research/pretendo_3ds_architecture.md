# Pretendo on 3DS: login-to-matchmaking chain and requirements for an emulator-like client

As of 2026-12-28. "Verified" = read in source at these HEADs: account fe57a1e (2026-12-12), friends fd97685 (2026-10-05), monster-hunter-4-ultimate 6f00f93 (2026-10-04), nex-protocols-common-go de856f7 (2026-11-30), nex-go b8a46b7 (2026-11-11), nimbus 6876a1f (2026-10-04), website 767d358 (2026-12-15), azahar 303e667 (2026-12-26). pretendo.network, forum.pretendo.network and 3dbrew.org returned HTTP 403 to page fetches (except where noted), so Pretendo doc text comes from the website's source repo.

**Read first:** Pretendo states it does not support recomp/decomp projects and may act against them (see the policy section).

## What is the 3DS login chain and what does NASC need?

### Takeaway
NASC (`nasc.pretendo.cc/ac`) issues a random token and a server ip:port. It is used twice: once for the friends server (game ID 00003200) and once for the game server, which is logged into with NEX Kerberos (username = PID, password = the NEX password) plus that token. MH4U has its own authentication + secure server pair.

### Cited Findings
Chain (verified):
1. Nimbus creates a second local friends account with NASC environment `test`, and IPS patches make the `test` URLs point at Pretendo — [3ds.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/3ds.md), [MainUI.cpp](https://github.com/PretendoNetwork/nimbus/blob/main/app/source/states/MainUI.cpp). The friends patch sets `https://nasc.pretendo.cc/ac/` — [nasc_url.s](https://github.com/PretendoNetwork/nimbus/blob/main/patches/friends/src/nasc_url.s)
2. NASC `POST /ac` (form-encoded; values in base64 with `+/=` replaced by `.-*`). Required fields: `action, fcdcert, csnum, macadr, titleid, servertype, gameid`; plus `userid`+`uidhmac` for an existing account or `passwd` for registration — [nasc.ts](https://github.com/PretendoNetwork/account/blob/master/src/middleware/nasc.ts)
   - Also sent by the console: `sdkver, gamecd, gamever, mediatype, romid, makercd, unitcd, bssid, apinfo, devname, fpdver, devtime, lang, region`, `ingamesn`; SVCLOC adds `keyhash, svc` — [ac-request-params.ts](https://github.com/PretendoNetwork/account/blob/master/src/types/services/nasc/ac-request-params.ts)
   - `fcdcert` is LocalFriendCodeSeed_B (0x110 bytes); its RSA signature is verified against Nintendo's LFCS key (error 121 if bad) — [nintendo-certificate.ts](https://github.com/PretendoNetwork/account/blob/master/src/nintendo-certificate.ts), [nasc.ts](https://github.com/PretendoNetwork/account/blob/master/src/middleware/nasc.ts)
   - `csnum` = serial (first letter selects model). `macadr` must be 12 hex digits with a Nintendo OUI. NASC does not take CTCert or SecureInfo_A itself — [nasc.ts](https://github.com/PretendoNetwork/account/blob/master/src/middleware/nasc.ts)
   - A device is keyed by hash of fcdcert; a different serial for a known fcdcert gives error 150. PID+uidhmac mismatch gives 122 (rate limited); the old HMAC format gives 153; banned account/device 102 — [nasc.ts](https://github.com/PretendoNetwork/account/blob/master/src/middleware/nasc.ts)
3. Server selection is by title ID and the account's `server_access_level` (prod/test/dev). `gameid` must equal the server's `game_server_id` (else 152); no server = 110; maintenance = 101 — [ac.ts](https://github.com/PretendoNetwork/account/blob/master/src/services/nasc/routes/ac.ts), [database.ts](https://github.com/PretendoNetwork/account/blob/master/src/database.ts)
4. LOGIN returns `locator` (ip:port), `token` (112 random bytes, encoded), `returncd=001`, `retry`, `datetime`. Token lives 1 hour. SVCLOC returns a service token (returncd 007) — [ac.ts](https://github.com/PretendoNetwork/account/blob/master/src/services/nasc/routes/ac.ts)
5. Friends server: PRUDP, access key `ridfebb9`, NEX 1.1.0, 16-byte session key; insecure Login enabled on the auth endpoint; secure `RegisterEx` validates the NASC token for game server ID 00003200 — [authentication.go](https://github.com/PretendoNetwork/friends/blob/master/nex/authentication.go), [register_ex.go](https://github.com/PretendoNetwork/friends/blob/master/nex/secure-connection/register_ex.go)
6. MH4U server: both auth and secure servers in one repo; access key `d44c6198`, NEX 3.6.1, structure headers on, game server ID `0011D701` — [authentication.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/master/nex/authentication.go), [register_common_authentication_server_protocols.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/master/nex/register_common_authentication_server_protocols.go)
   - Auth is TicketGranting `LoginEx` with username = PID string and extra data `AuthenticationInfo`/`AccountExtraInfo` carrying the NASC token. The server checks token type, expiry, PID match and ban through the account server — [login_ex.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/master/ticket-granting/login_ex.go), [authentication.go](https://github.com/PretendoNetwork/nex-protocols-common-go/blob/master/globals/authentication.go)
   - Kerberos key = MD5 applied iteratively to the NEX password, 65000 + (PID % 1024) times — [kerberos.go](https://github.com/PretendoNetwork/nex-go/blob/master/kerberos.go); the server fetches the password by PID over gRPC — [password_from_pid.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/master/globals/password_from_pid.go)
   - Secure server protocols: SecureConnection (insecure Register enabled), NATTraversal, MatchMaking, MatchMakingExt, MatchmakeExtension (GetMyBlockList stubbed empty). Matchmake attribute index 2 (region) is cleared so MH4U and MH4G mix — [register_common_secure_server_protocols.go](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/blob/master/nex/register_common_secure_server_protocols.go)
7. NAT check: Nimbus's socket patch redirects the Nintendo NNCS hosts to `nncs1.app.pretendo.cc` / `nncs2.app.pretendo.cc` — [socket main.s](https://github.com/PretendoNetwork/nimbus/blob/main/patches/socket/src/main.s)

Background (undated, secondary): NASC sends `X-GameId` and `CTR FPD/%04X` User-Agent headers, and Nintendo's server required the common client certificate `ctr-common-1` — [Pretendo nintendo-wiki NASC](https://nintendo-wiki.pretendo.network/docs/3ds/nasc). On console the friends account save holds the NEX password and the 8-char PID HMAC used for NASC — [3dbrew FRD Savegame](https://www.3dbrew.org/wiki/FRD_Savegame) (search snippet only; page not fetched).

### Inferences
- A recomp that runs the game's own NEX library needs only a working substitute for the `frd` calls (NASC token, locator, PID, NEX password) plus UDP sockets; PRUDP/Kerberos/matchmaking are in the game code. A recomp that does not run that code would have to reimplement NEX.
- P2P gameplay after matchmaking is console-to-console UDP through NAT traversal, so a client's socket layer must expose a real reachable UDP port and report station URLs correctly.

### Gaps
- Whether Pretendo's production NASC requires a TLS client certificate is not visible in application code (TLS terminates in front of it).
- The MH4U server has no update-version check in the code read; which title version (1.1 vs 1.3.0) consoles must match is enforced, if at all, by the game. Not verified.
- Deployed production config may differ from repo HEAD.

## What does Pretendo say for Azahar/Citra/emulators?

### Takeaway
Citra is not supported; Azahar is, and only after copying real-console data with Artic Setup Tool. No account or save is copied.

### Cited Findings
- "Citra is not supported. Please use Azahar instead." — [citra.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/citra.md). Only official Azahar builds are supported — [azahar.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/azahar.md)
- Steps: homebrewed 3DS with Luma3DS 13.3.1+; run Artic Setup Tool; in Azahar do "Set Up System Files" for Old 3DS and then New 3DS (also downloads system titles); tick "Enable required LLE modules for online features" (no savestates); install Nimbus into the emulated SD, select Pretendo; PNID link optional. "Artic Setup Tool does not copy your account or save data." — [azahar.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/azahar.md)
- Files Azahar fetches from the console: SecureInfo_A, LocalFriendCodeSeed_B, movable.sed, OTP (CTCert comes from OTP); "linked" requires valid OTP + SecureInfo_A + LFCS_B. Unlink deletes those plus the act, nim and frd saves — [artic.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/loader/artic.cpp), [unique_data.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/hw/unique_data.cpp)
- Pretendo FAQ: "if you are using an emulator, you still need a real console." — [en_US.json](https://github.com/PretendoNetwork/website/blob/master/src/locales/en_US.json). Staff: emulator-only access was "immediately abused by cheaters" (2024-07-28) — [website#317](https://github.com/PretendoNetwork/website/issues/317)
- ToS: third-party services receiving console-unique data could let bad actors impersonate your console; Pretendo may restrict any user or console — [terms-of-service.md](https://github.com/PretendoNetwork/website/blob/master/content/terms/terms-of-service.md)
- How Azahar works (verified): the friends module runs as LLE (`is_online_recommended` true; also ACT, NIM, BOSS, CECD), while HTTP, SOC, SSL are HLE — [service.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/hle/service/service.cpp). Luma-style sysmodule IPS patches on the emulated SD are applied to LLE modules — [ncch_container.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/file_sys/ncch_container.cpp). It generates a Nintendo-OUI MAC — [cfg.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/hle/service/cfg/cfg.cpp). It reports game cards as SD to `friends` to avoid sending `romid` — [fs_user.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/hle/service/fs/fs_user.cpp)
- The user's premise "install docs say crossplay with Citra/Azahar is possible": no such Citra statement exists in the website source at HEAD; the only MH4U crossplay statement found is MH4U <-> MH4G — [blog 2025-06-02](https://github.com/PretendoNetwork/website/blob/master/content/blog/6-2-25.md)

### Inferences
- Console <-> Azahar play works because both are ordinary NEX clients on the same server with distinct PIDs.
- Because no account is copied, the emulator registers its own NEX account (new PID/friend code) linked to the same device record (`linked_pids` in nasc.ts). So a recomp using one brother's console files gets a separate identity, but a ban on that device would also hit the physical console.
- Using one console's files on console and emulator at the same moment: no explicit rule found in the docs/ToS. Per-person dumps (each brother's own console) is the safe design; files should never be shared or uploaded.
- Azahar applies only the IPS for modules it runs as LLE, so Nimbus's HTTP/SOC/SSL patches likely do nothing there. NAT-check hostname redirection in Azahar is unexplained (no `nncs` string in its source).

### Gaps
- The rendered pretendo.network/docs/install index page could not be fetched; it may carry a sentence not in the markdown.
- No official statement on concurrent use of identical console IDs.

## Is a PNID/NNID needed, and how is a NEX account created?

### Takeaway
No PNID for MH4U-type online play; only the friends (NEX) account, created automatically by the friends module via NASC plus the friends server.

### Cited Findings
- "using a PNID is also not required for most games"; only Badge Arcade is named as requiring one — [3ds.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/3ds.md)
- Registration: NASC request with title ID `0004013000003202` (friends module), `passwd` (console-chosen, 16 chars) and no PID/uidhmac. Server creates a NEX account, random PID 1000000000-1799999999, friend code, and links the device by fcdcert/serial/MAC — [nasc.ts](https://github.com/PretendoNetwork/account/blob/master/src/middleware/nasc.ts), [nex-account.ts](https://github.com/PretendoNetwork/account/blob/master/src/models/nex-account.ts)
- The console then gets PID and PID HMAC (8 chars, HMAC-SHA256 based) from the friends server's `AccountManagement::NintendoCreateAccount` — [nintendo_create_account.go](https://github.com/PretendoNetwork/friends/blob/master/nex/account-management/nintendo_create_account.go)
- System transfers are not supported — [3ds.md](https://github.com/PretendoNetwork/website/blob/master/content/docs/install/3ds.md)

### Inferences
- A recomp client must persist PID, NEX password and PID HMAC (the frd account save); losing them means a new account. Importing Azahar's already-set-up frd save and console files is the smallest route for a recomp: it avoids implementing registration at all.

### Gaps
- Exact friends-save byte layout not verified (3dbrew 403; Azahar runs the real sysmodule instead of parsing it).

## Does Pretendo have a live MH4U server?

### Takeaway
Yes: public (out of beta) since at least 2025-06-02, with code maintained in October 2026. Live uptime was not tested.

### Cited Findings
- Beta release announced 2024-11-01 — [blog 11-1-24](https://github.com/PretendoNetwork/website/blob/master/content/blog/11-1-24.md)
- 2025-06-02: "Monster Hunter 4 Ultimate has officially left beta testing!" with region lock removed, experimental MH4U/MH4G crossplay — [blog 6-2-25](https://github.com/PretendoNetwork/website/blob/master/content/blog/6-2-25.md)
- Public repo, last commit 2026-10-04 (library update, health check, friends gRPC) — [monster-hunter-4-ultimate](https://github.com/PretendoNetwork/monster-hunter-4-ultimate); zero open issues when fetched — [issues](https://github.com/PretendoNetwork/monster-hunter-4-ultimate/issues)
- Forum announcement (seen only as a search summary) says it is almost feature complete, missing blacklisting — [New Year 2025 announcements](https://forum.pretendo.network/t/new-year-2025-announcements/9198)
- Azahar 2125.1.2 user crashed on joining an online gathering hall on Pretendo (opened 2026-06-19, closed as stale 2026-09-28, no fix) — [azahar#2226](https://github.com/azahar-emu/azahar/issues/2226)
- Cross-build incompatibility: MH4G on old Citra Canary could not join MH4U hosted on Azahar 2125.1 (local multiplayer context, 2026-04) — [azahar#2051](https://github.com/azahar-emu/azahar/issues/2051)

### Gaps
- pretendo.network/progress not fetchable. Current production status on 2026-12-28 unconfirmed. A search summary mentions a friends-service outage (x01-0112) starting 2026-08-03 — [forum](https://forum.pretendo.network/t/pretendo-stopped-working-suddenly/29624) (not read).

## SSL: what certificates does a client need?

### Takeaway
On console, Pretendo access relies on patching the SSL module to stop verifying root CAs. A non-console client needs no special CA from Nintendo; it should trust normal public CAs (to be confirmed) and may need the `ctr-common-1` client certificate.

### Cited Findings
- Nimbus's SSL patch is the submodule [TraceEntertains/3DS-SSL-Patch](https://github.com/TraceEntertains/3DS-SSL-Patch): "a patch for the 3DS SSL module to disable Root CA Verification" — [nimbus .gitmodules](https://github.com/PretendoNetwork/nimbus/blob/main/.gitmodules)
- Miiverse/Juxtaposition additionally gets its own root CA (`juxt-prod.pem`, `rootca.der`) — [certs.s](https://github.com/PretendoNetwork/nimbus/blob/main/patches/miiverse/src/certs.s)
- The HTTP patch rewrites `nintendowifi.net`, `nintendo.net`, `pokemon-gl.com` to `pretendo.cc` when the account is Pretendo — [http main.s](https://github.com/PretendoNetwork/nimbus/blob/main/patches/http/src/main.s)
- Azahar disables server certificate verification entirely — [http_c.cpp](https://github.com/azahar-emu/azahar/blob/master/src/core/hle/service/http/http_c.cpp). It loads ClCertA (`ctr-common-1`) from system data, with a built-in fallback (same file)

### Inferences
- A new client should not copy "verification off": console-unique files and the NEX password travel in the NASC request. Verify TLS against the OS trust store, with a pinned exception only if Pretendo's chain requires it.

### Gaps
- Which CA actually signs `nasc.pretendo.cc` was not checked (no requests sent to live auth servers, per constraint).

## Is there a Pretendo policy on third-party/unofficial clients?

### Takeaway
Yes, and it is adverse to this project: recomps are explicitly unsupported and may be moderated; only Cemu and Azahar are approved unofficial clients.

### Cited Findings
- FAQ "Does Pretendo Network support decomp/recomp projects?": "We do not officially support or condone the use of any existing Wii U/3DS recomp/decomp projects. These projects may contain inaccuracies that affect others during online play, in which case we may take appropriate action as we would with any other unofficial clients... The only unofficial clients we support are highly accurate, and well understood, emulators such as Cemu and Azahar. Your use of any unapproved unofficial clients is done so at your own risk." Added 2026-11-02 — [en_US.json](https://github.com/PretendoNetwork/website/blob/master/src/locales/en_US.json); proposal opened 2026-11-01, closed completed 2026-11-07, motivated by AI-built recomps aiming to use Pretendo — [website#481](https://github.com/PretendoNetwork/website/issues/481)
- ToS: unauthorized clients are used at the user's own risk, and Pretendo "may take appropriate action" if their inaccuracies affect others — [terms-of-service.md](https://github.com/PretendoNetwork/website/blob/master/content/terms/terms-of-service.md)
- FAQ: they regularly apply account and console bans, and changing a serial does not evade them — [en_US.json](https://github.com/PretendoNetwork/website/blob/master/src/locales/en_US.json)

### Inferences
- Risk is to the brothers' accounts and physical consoles (the recomp would present a real console's identity). The PR should say so plainly, require user-supplied own-console data, never bundle or upload it, and ideally the user should ask Pretendo staff before shipping. A self-hosted stack (account + friends + MH4U servers are open source) avoids the policy but then stock consoles must be pointed at it instead of Pretendo.
- The legitimate alternative that already works today is Azahar + Pretendo (saves transfer between console and Azahar).

### Gaps
- Code of Conduct text itself (forum) could not be fetched.
