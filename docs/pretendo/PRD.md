# PRD: Internet hunting between 4u-native and real 3DS consoles

> **Superseded.** The current requirements are in `docs/PRD-online-play-node.md`; start at `docs/ONLINE-PLAY-STATUS.md`. This file describes the earlier plan to play through Pretendo's live service with console files, which the owner dropped. Kept for its research references.

Target: PR to khorne-hub/4u-native (read at HEAD 498d508). Date: 2026-12-28. Status: draft for owner decisions (section 9).

Sources: **[GAP]** recomp_gap_analysis.md, **[ARCH]** pretendo_3ds_architecture.md, **[AZ]** azahar_online_implementation.md, **[NEX]** mh4u_nex_protocol.md. All findings are from static reading. Nothing has been built, run or tested against a server.

## 1. Problem and objective

**Objective (owner):** "Allow internet play between N3DS systems and MH4U recompiled natively for other devices; full Gathering Hall experience. Must work through the native online mode within the application." Existing saves with hundreds of hours must keep working.

**Problem.** "Playing together" today is the game's Local Play tunnelled over rooms. A stock 3DS cannot join those. The game's own Internet mode reaches consoles, but the OS layer under it is fake ([GAP] §0, §2):

- `frd:u` fakes login with PID 0. `RequestGameAuthentication` (0x28) returns success and never signals its event. This is the first known failing call.
- `soc:U` has no host sockets. Every connect or send fails.
- There is no HTTPS client for the login server (NASC). `http:C` always fails and `ssl:C` does not exist.
- Console identity is random and cannot be imported.

**Why it should be tractable.** The game's own network code (NEX) is recompiled and runs. We supply console services; we do not rewrite matchmaking or hunt netcode ([GAP] §0, [ARCH] login chain). This is an inference until the M0 trace confirms it.

**Goal metric:** share of attempted mixed hunts (recomp plus 3DS) that reach the quest reward screen with nobody dropped. Target: at least 9 of 10 on home broadband.

## 2. Users and scenarios

| # | Scenario | Done when |
|---|---|---|
| S1 | Recomp player joins a brother's 3DS hall | Finds it, joins, completes a quest, gets rewards |
| S2 | 3DS brother joins a recomp-hosted hall | Same, with the recomp as host |
| S3 | Mixed 4-player hunt, two or more 3DS plus recomp | All four finish; saves load afterwards on both platforms |

## 3. Scope

**In:**
1. `frd:u` game authentication and service locator against a configurable NASC server, returning a real PID, friend code and NEX password.
2. Real UDP (and only as much TCP as the trace shows) in `soc:U`, off unless Internet play is enabled.
3. HTTPS POST for NASC using the platform stacks (Android Java, Windows WinHTTP). No new TLS dependency ([GAP] §5).
4. Import of the user's own console identity; settings for server address and trust.
5. Guards so the port does not drop or desync consoles.
6. Android and Windows. Docs (English and Spanish), CHANGELOG, THIRD_PARTY.

**Not doing:**

| Cut | Why |
|---|---|
| Joining today's rooms/hubs from a 3DS | Different protocol; the two cannot reach each other ([GAP] §6) |
| NEX/PRUDP/PIA reimplementation | The game already contains it |
| Creating a new online account inside the app | Needs a friends-server client. Import instead ([ARCH] account section) |
| Friends list, presence, invitations, friend-only halls | Not needed to search and join a hall (unverified). Added only if the trace demands it |
| Relay server, UPnP | Pretendo has no relay and it is unknown whether the game could use one ([NEX] Q4) |
| DLC menu / event quest download | Original service is gone; the app already imports the user's files ([NEX] Q5) |
| `ssl:C`, `act:u` tokens, BOSS, SpotPass, StreetPass | Built only if the trace shows a call |
| Shipping keys, certificates or anyone's console data | Legal and safety |

## 4. Server choice and ban risk (owner decision)

**The facts.** Pretendo's FAQ (entry added 2026-11-02) says it does not "support or condone" 3DS recomp/decomp projects, may act against them as unofficial clients, and supports only Cemu and Azahar ([ARCH] policy). Pretendo bans accounts and consoles. The recomp presents identity dumped from a real 3DS, so **a ban could hit the physical console**, and possibly the brothers' halls if their play is judged affected.

| Option | What it means | Risk and cost |
|---|---|---|
| A. Self-hosted stack (account + friends + MH4U server, all open source) | Default supported target | No Pretendo ban risk. Someone runs a server. **Brothers' 3DS must be patched to point at it** instead of Pretendo (custom build of the Nimbus patches; unverified effort) and use a separate account there |
| B. Ask Pretendo for approval | Send them the design and M0 trace | Only route to official, sanctioned play. May be refused; the FAQ suggests it will be |
| C. Official Pretendo at own risk | User types the server address and accepts a warning | Matches how the brothers play today. Real risk of account and console ban |
| D. No code: Azahar + Pretendo | Already supported by Pretendo; saves move between console and Azahar ([ARCH] policy) | Meets "play with brothers" today but not "inside the recomp". One MH4U success report and one unresolved hall crash ([AZ] §6) |

**Recommendation:** build and accept against **A**, pursue **B** in parallel from day one, leave **C** off by default behind an explicit warning, and use **D** now if the brothers want to hunt before this ships. A does not by itself deliver "brothers keep using Pretendo"; only B or C does.

The server address is a setting. No Pretendo or private address is hard-coded as an active default.

## 5. Requirements

All Must unless marked. "Trace" means a `--trace-svc` log.

**Behaviour**
- **FR-1** With Internet play disabled (default), behaviour is unchanged: no host socket or HTTPS request is opened, and existing tests pass.
- **FR-2** Settings hold the NASC address, any other hostnames the game resolves (including NAT-check hosts), and the trust setting. Changing them needs no rebuild.
- **FR-3** Choosing a server that is not self-hosted shows a warning (EN/ES) naming the ban risk to account and console. It is accepted once per server address.
- **FR-4** The user can import their own console identity: LocalFriendCodeSeed_B, serial (SecureInfo_A), MAC, and NEX PID, password and PID HMAC. Invalid or incomplete input is rejected with a message naming the missing item, and nothing is half-saved.
- **FR-5** `frd:u` 0x28/0x29 performs NASC LOGIN off the scheduler thread, signals the event on success, failure and timeout, and returns address, port and token.
- **FR-6** `frd:u` 0x2A/0x2B does the same for the service locator, if the trace shows the game uses it.
- **FR-7** `GetMyFriendKey`, `GetMyPassword`, login state and last-result/error calls return real values from the imported identity. NAT property calls return truthful or documented fixed values.
- **FR-8** Any NASC or network failure shows the game's own error path within 30 s. No hang.
- **FR-9** `soc:U` sends and receives over host sockets: same bound port for NAT check and peers, correct source address, non-blocking and poll, DNS off the main thread, real LAN IP from `GetHostId`/`GetNetworkOpt`. Verified by a loopback UDP test.
- **FR-10** Every command the trace shows the game calling on the Internet path has a handler. No silent "success with no data" remains on that path.
- **FR-11** During an Internet session the game clock never pauses (settings menu, background, stall pause). If Android kills or suspends the app, the session ends cleanly.
- **FR-12** During an Internet session, monster HP factors are 1.0, the added Caravan quests are not listed in the hall, and cheats are off. The user's settings return afterwards.
- **FR-13** Internet play never alters a save except as the game itself does. The app copies the save before the first Internet session.
- **FR-14** The app shows a clear message if the game is not version 1.3.0 (see Q5).
- **FR-15 (Should)** Passcode-protected halls work. Pretendo's server code refuses some join methods for passworded sessions, so test which one the game uses ([NEX] Q3).

## 6. Non-functional

- **Identity privacy.** Files stay in the app's private storage, are never uploaded anywhere except the fields NASC requires to the chosen server, never logged, excluded from save export and diagnostics, and deletable from settings. Each player uses their own console's dump. Never run the same identity on 3DS and recomp at once (conflicts likely, [AZ] §2).
- **TLS.** Verify certificates and hostname against the OS trust store. For self-hosting, allow a user-imported CA or pinned certificate. There is no "disable verification" switch; Azahar disables it and we do not copy that ([ARCH] SSL).
- **Client certificate.** If a server requires `ctr-common-1`, the user supplies it. It is Nintendo key material and is not committed, even though Azahar embeds it.
- **Licences.** The repo's `LICENSE` is GPL-3.0; `ADDITIONAL-TERMS` licenses khorne-hub's material as GPL-3.0-or-later with section 7 terms: keep credits and notices, mark modified versions as changed, no use of the "4u-native" name to name or promote a modified build.
  - Azahar (GPL-2.0-or-later) code may be derived under GPL-3, with the repo's "Derived from Azahar" header and a `THIRD_PARTY.md` entry ([GAP] §1).
  - Pretendo's account and MH4U servers are AGPL-3.0: use them as protocol references and **do not copy code into the app**. A modified self-hosted server must offer its source to its users.
  - Nimbus is GPL-3.0; keep any custom patch build in a separate repo. Licences of nex-go and libctru are unverified.
- **Repo conventions.** C++20, a doctest file per new module, bilingual UI text, no game data or keys committed. Tests that pin offline behaviour stay valid because networking is opt-in.
- **Smallest change.** Extend existing services, reuse the socket pattern in `net/hubs.cpp` and deferred replies. Name each shortcut in a `shortcut:` comment.

## 7. Milestones (thin vertical slices)

| M | Slice | Size | Exit gate |
|---|---|---|---|
| **M0** | Trace-only spike: legal dump, choose Internet, log service calls. Add only throwaway fakes needed to see the next call. Also find where PID/password/HMAC can be exported | S | Ordered call list; identity export route confirmed or not. **Re-plan here**: today's call order is inferred |
| **M1** | Login: self-hosted stack up; identity import; HTTPS; `frd` 0x28 | M-L | Server log shows a valid NASC token for the recomp |
| **M2** | Hall visible: host sockets and DNS | L | Recomp lists and creates halls on the self-hosted server |
| **M3** | First mixed hunt: one patched 3DS plus recomp, same LAN then two homes; clock and HP guards | M | S1 and S2 complete once each |
| **M4** | Hardening and PR: 4 players, errors, warnings, Windows and Android, docs | M | Section 8 passes |
| **M5** | Official Pretendo, **only** with approval or an explicit owner decision under option C | S-M | One S1 run; unknowns: production TLS chain, client certificate |

Rough code size for the known gaps is about 1,700 to 2,900 lines ([GAP] §6, estimates). Split the upstream PR (identity and login; sockets; guards) if the maintainer prefers.

**Rollout and rollback.** Ship disabled by default, marked experimental. Rollback is turning the setting off; revert the PR if it changes offline or room play, or corrupts a save. Stop official-server use immediately on any warning or ban.

## 8. Acceptance: "full Gathering Hall experience"

On the self-hosted server, with at least one stock-firmware-game 3DS:

1. S1, S2 and S3 pass on Android and on Windows.
2. 9 of 10 consecutive hunts finish with no drop or visible desync (home broadband).
3. In the hall: search, create, join, leave, rejoin, passcode (FR-15), quest post and accept, preset/typed chat, guild card exchange, arena, post-quest rewards. Each is checked by hand and recorded pass/fail.
4. A two-hour session survives the recomp opening settings and briefly backgrounding.
5. Saves load correctly on both platforms afterwards.
6. A 3DS-to-3DS baseline is run first, so server faults are not blamed on the port.
7. Cellular/CGNAT is tested and its result documented. It is not a pass requirement.

## Risks

| Risk | Mitigation |
|---|---|
| Ban of account or console | Self-host default, warning, own-console data, ask Pretendo |
| Call order or protocol differs from inference; game rejects something unexpected | M0 first; stop and re-plan |
| PID/password/HMAC cannot be exported from a console | M0 gate. Fallback is in-app registration, which is much larger |
| Symmetric NAT or CGNAT blocks peers (no relay) | Home Wi-Fi as supported setup; document it |
| Pretendo hall bugs (2026 reports; fix probably deployed, unverified) | Baseline run; keep self-hosted server current |
| Timing differences or interpreter fallback cause drops | Guards (FR-11); check the missing-functions log in M0/M2 |
| Self-hosting the stack or repointing the 3DS proves too hard | Try it early in M1; fall back to B, C or D |
| Maintainer declines the PR because of Pretendo's policy | Ask before M1; otherwise keep a clearly renamed fork |

## 9. Open questions for the owner

**Q1. Which server?** Your brothers use Pretendo, which says it does not support recomps and may ban ([ARCH] policy). It decides whether your family's consoles are at risk and whether brothers must repatch. Options: A self-host, B ask Pretendo, C official at own risk, D use Azahar instead (section 4). **Recommendation:** A + B; D in the meantime; C only as your informed choice.

**Q2. Do you have your own 3DS with custom firmware?** The recomp needs identity from a real console you own ([ARCH] NASC, [AZ] §2). Without one there is no legitimate identity, and borrowing a brother's means conflicts and shared ban risk. Options: your own console; a spare bought for this; stop. **Recommendation:** your own, and confirm before any work.

**Q3. Will your brothers patch their consoles for a private server?** Option A needs it (section 4), and it may take them off Pretendo while switched. Options: yes; no (then only B or C keeps their setup); test with one brother. **Recommendation:** test with one brother in M1, including how to switch back.

**Q4. Who runs the server?** Option A needs an always-reachable host with public UDP ports. It affects cost and upkeep. Options: a home machine; a small cloud VM (likely a separate recurring cost, price not checked). **Recommendation:** home machine for M1-M3, decide on a VM after the first mixed hunt.

**Q5. Which game version and region do you all run?** The repo's README requires 1.3.0 for its rooms; one outside guide mentions 1.1 and others differ for USA/EUR ([NEX] Q6, [AZ] §6). A mismatch may simply hide halls. Options: all on the same region and update; test cross-region later. **Recommendation:** all on the latest update, same region for acceptance.

**Q6. Where do you and your brothers connect from?** Cellular or carrier NAT may fail with no workaround ([NEX] Q4). Options: home broadband only; also mobile. **Recommendation:** promise home broadband only.

**Q7. Upstream PR or your own fork?** The maintainer has not been consulted, and `ADDITIONAL-TERMS` restricts naming of modified versions. Options: open an issue with this PRD first; build then submit; fork. **Recommendation:** open the issue first.

**Unverified items for M0/M1:** exact calls and order; whether PID 0 is rejected earlier; identity export and file layout; PID HMAC derivation; whether a friends-server session is needed; whether production NASC needs the client certificate; PRUDP version; NAT-check behaviour; whether the self-hosted stack runs end to end; whether existing characters behave normally under a new online PID.
