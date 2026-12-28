# PRD: Online Play node for the MH4U port

Repository: `Zabhahs/4u-native-wifi-crossplat` (GPL-3.0-or-later). Status: proposal, nothing built.
Date: 2026-12-28.

## 1. Problem

Family members overseas own real 3DS consoles and MH4U. The owner plays the native port.
The two cannot play together: the port's multiplayer is the game's Local Play carried over
emulator-style rooms, which a 3DS cannot join. Nintendo's servers closed in April 2024.
Pretendo's replacement works for 3DS consoles, but joining it from anything that is not a
console needs identity files dumped from a 3DS, which the owner does not want to do.

## 2. Goal

A port device hosts an "Online Play node". A modded 3DS picks **Internet** in the stock game's
Gathering Hall menu, sees the halls on that node, and hunts with port players and with other
modded 3DS consoles on the same node. No file is ever dumped from a console to make this work.

## 3. What the research established

- **Hunts run directly between players.** The server only does login, hall search and join, and
  introduces players' network addresses to each other. Read from Pretendo's MH4U server source.
- **There is no relay.** Two players behind strict routers cannot connect, on Pretendo or on ours.
- **Pretendo's MH4U server is open source** (AGPL-3.0) and small. We copy it, not rewrite it.
- **The port already makes its own console identity**, so it needs no dump. The node gives it an
  account on first contact.
- **The port's Internet mode is off.** Sockets act as "no network"
  (`mh4n/native/src/services/soc/soc_u.cpp`), the login call `RequestGameAuthentication` is
  unanswered (`services/frd/frd_u.cpp`), secure connections are missing (`ssl:C` not registered).
  Nothing hides the menu option.
- **The port has a call trace** (`--trace-ipc`). No new code is needed to record what the game asks for.
- **The port has no automatic port opening** (UPnP). New work.
- **MHGU is a Switch game.** A 3DS cannot run it. Scope is MH4U only (section 10).

## 4. How it works

1. Host turns on **Host Online Play** in the port's settings. The app starts the node and asks
   the router to open its ports.
2. The node lists itself (section 10, L1-L6). No address is shared by hand unless the host
   chooses "unlisted".
3. On a 3DS, the companion homebrew shows the online nodes. The player picks one, starts MH4U
   and picks Internet.
4. The 3DS logs in to the node. The node accepts any console.
5. The game lists Gathering Halls held by the node. The player joins one.
6. The node swaps the players' addresses. The hunt runs directly between devices.
7. Port players do the same from the port's own Internet menu.

## 5. Requirements

### Node (new)
- N1. Answers the game's login request (the "NASC" web call) and returns a token and the node address.
- N2. Runs the game server: login, hall create/search/join, address introduction. Start from
  Pretendo's `monster-hunter-4-ultimate`.
- N3. No identity, certificate, serial, MAC or ban checks.
- N4. Makes and stores one account per device (ID and password) in a local file. No Postgres,
  no link to Pretendo's account service.
- N5. Answers the minimum the 3DS friends service needs to count as "online". Size unknown until tested.
- N6. One program, no installer, started and stopped by the app. PC first.
- N7. Opens its ports through UPnP, and shows a clear message with the ports to forward by hand
  when that fails.

### Port
- P1. Real sockets in `soc_u.cpp`.
- P2. `frd_u.cpp` answers the game's login calls from the node (commands 28, 29, and the
  server-address calls 2A-2D as the trace shows are needed).
- P3. Secure connection service only if the trace shows the game needs it.
- P4. Settings: Host Online Play switch (listed or unlisted), node list with a typed-address
  field, status line.
- P6. The node announces itself and signs its status answer with its own key (L1, L4, L4a).
- P5. Local Play over rooms keeps working unchanged.

### 3DS companion homebrew
- H1. Based on Pretendo's patcher (Nimbus, GPL-3.0) with the server address set to the node
  the player picks from the list. Needs custom firmware (Luma3DS 13 or later).
- H2. Limited to MH4U if the patch format allows; otherwise it applies while switched on and
  the player switches it off for other games.
- H3. Uses a separate friends account for the node, as Pretendo's patcher does, so the
  console's original account is untouched. A full console backup is taken first.
- H4. The node is chosen from the list, or typed by hand, without rebuilding the homebrew.
- H5. Lists only nodes that answer and whose signed answer verifies; favourite and block by node ID.

## 6. Out of scope for the first version

- A relay for players behind strict routers.
- Moderation of listed nodes (bans, reports).
- Friends list, messages, DLC download.
- Hosting from Android (later). Generations, XX and every other game.
- Any connection to Nintendo's or Pretendo's live services.

## 7. Risks

| Risk | Effect | How we find out |
|---|---|---|
| The recompiled game's own online code does not run correctly once sockets work | Port side stalls; largest unknown | Milestone 1 |
| The 3DS friends service needs more than a minimal answer | N5 grows into a second server | Milestone 3 |
| The address-check servers need two public IPs | Leave that one check pointed at Pretendo's | Milestone 3 |
| Strict home routers block direct connections | Some pairs cannot hunt together | Milestone 3, real networks |
| Pretendo's own halls are reported unstable for MH4U | We inherit the bug | Milestone 2 |
| Licence: node is AGPL-3.0, port is GPL-3.0 | Ship the node as its own program with its own source and notices. Not legal advice | Before release |
| No 3DS in the build environment | Console steps need the owner or a brother to test | Milestone 3 |

## 8. Milestones

| # | Work | Done when | Needs |
|---|---|---|---|
| 0 | Run the port with the call trace and pick Internet | We have the list of calls and the first one that stalls | Owner, 10 minutes |
| 1 | Port Internet mode (P1-P3) against Pretendo's MH4U server run unchanged on the same PC | Two port devices meet in a hall and start a hunt | Owner to run two devices |
| 2 | Slim node (N1-N4, N6): strip checks, local file store | Milestone 1 repeats on the slim node | - |
| 3 | 3DS joins (H1-H4, N5) | One real 3DS hunts with one port device on the same Wi-Fi, then across the internet | A modded 3DS |
| 4 | Host switch, UPnP, status and error messages (N7, P4) | Hosting takes one switch | - |
| 5 | Self-listing nodes with signed answers (L1-L6, P6, H5) in the homebrew and the port | A 3DS picks between two online nodes with no address typed | A modded 3DS |

Milestone 1 is the go/no-go point. If the game's own online code will not run in the port,
the fallback is option B below.

## 9. Options considered

- **A. Own node (this PRD).** No dumps. Most work.
- **B. Everyone uses Pretendo.** The 3DS consoles work today with the stock patcher. The port
  still needs Milestone 1, and would also need identity files dumped once from a console. Least
  server work; rejected by the owner because of the dump.
- **C. Carry 3DS Local Play over the internet into the port's rooms.** Needs new 3DS homebrew
  that nobody has written. Not pursued.

## 10. Decisions (owner, 2026-12-28)

1. **Discovery: a node list.** The stock game has no node picker: it logs in to one address and
   sees that node's halls. So the picker lives in the 3DS homebrew.
   Every install of the fork can be a node, so nodes list themselves. Nobody edits a list.
   - L1. A node that turns on Host Online Play announces itself (name, current address, port,
     player count) to a directory, and repeats every minute. It drops off the list when the
     announcements stop. No dynamic-DNS name is needed.
   - L2. The homebrew asks the directory for the list at start, shows the online nodes, and
     points the game at the one the player picks. The homebrew updates itself from GitHub releases.
   - L3. The port reads the same list for its own Internet menu.
   - L4. Directory: nothing hosted by us. Proposed: the public BitTorrent DHT. Every node
     announces under one fixed key; the homebrew and the port look that key up and get the
     nodes' addresses, then ask each node directly for its name and player count. Plain UDP,
     a small C library (`jech/dht`, MIT) usable in both the port and 3DS homebrew.
     To verify: that it runs on a 3DS, lookup time, behaviour on restrictive networks.
     Same Wi-Fi needs no directory (broadcast), and an address typed by hand always works.
   - L4a. Each node has its own signing key, made on the device (reuse the key the port's chat
     already makes). The node signs its status answer. The homebrew lists only entries that
     answer and verify, shows a stable node ID, and lets the player favourite or block a node.
     A shared key built into the app is not used: the source is public, so everyone would hold it.
   - L5. A host can choose "unlisted" and share the address by hand.
   - L6. Listing publishes the host's IP address, as public rooms do today. Say so at the switch.
2. **Console account: accepted.** The second friends account is used only with nodes.
   Names: the node is a "Caravan", the 3DS homebrew is "Caravan Pass", the account is the
   "Caravan account".
3. **Scope: MH4U only.** Generations and XX are dropped.

## 11. Success measure

A brother overseas, on a modded 3DS, joins a hall hosted from the owner's PC and finishes a
hunt with the owner on the port. Setup on the 3DS is done once and takes under 15 minutes.

## Sources

- https://github.com/PretendoNetwork/monster-hunter-4-ultimate
- https://github.com/PretendoNetwork/nex-protocols-common-go
- https://github.com/PretendoNetwork/nimbus
- https://github.com/PretendoNetwork/account
- https://github.com/kinnay/NintendoClients/wiki/NASC-Server
- https://github.com/kinnay/NintendoClients/wiki/PRUDP-Protocol
- https://github.com/kinnay/NintendoClients/wiki/Pia-Overview
- https://matthewl246.github.io/pretendo-docker/setup/connecting/3ds/
- https://forum.pretendo.network/t/gathering-hall-instability-monster-hunter-4-generations-monster-hunter-4-ultimate/29521

## 12. Corrections from the findings document (2026-12-28)

Source: `docs/online-play-findings.md` on branch `claude/hopeful-wright-gm9cb0` (draft pull
request 1), section 5, items k1 to k14. Where this section and an earlier one disagree, this
section wins. Nothing here was run with the game, a server or a console.

- **Base branch (k10).** Build on `claude/hopeful-wright-gm9cb0`. It already has real sockets
  (`--internet`), the login calls in `frd:u`, secure web requests in both apps and a settings
  switch. Section 3's "Internet mode is off" is out of date. P1 is done, most of P2 is done.
  P3 is dropped: the game never calls `ssl:C`, and never sends commands 2C/2D.
- **Identity (k1).** That branch refuses to log in without console files and a typed account.
  It only checks their format. Change: the port makes synthetic files, an account ID and a
  password on first use and sends the password in its first login, and the node stores it.
  No console dump.
- **Certificates (k2).** Both apps verify the node's certificate, so a bare IP or self-signed
  node is refused. Change: each node's certificate fingerprint travels with its signed list
  entry and the apps pin it. No "verification off" switch.
- **Node address in the port (k3).** The node list and typed address must set both the login
  address and the address-check host.
- **Pretendo and the port (k4).** Pretendo does not support recompiled clients and may ban,
  including the console whose identity is presented. The port is not pointed at Pretendo's
  live service. This also rules out option B.
- **Address check (k5).** The node hosts it on one IP and accepts weaker router detection.
  Nothing points at Pretendo. Replaces the risk-table row that said otherwise.
- **Node size (k6, k7).** Pretendo's MH4U server needs PostgreSQL and two helper services, and
  a 3DS needs a friends server with account creation. N4 and N5 become explicit work: replace
  the storage with a local file, replace the two helper clients, and add a small friends
  server (login, register, create account, the rest stubbed).
- **Homebrew (k8, k9).** The patcher has the server address compiled in, 37 characters at
  most, and its patches apply to the whole console. Changes: the homebrew rewrites the patch
  when a node is picked and reboots; H2's "MH4U only" limit is dropped; node addresses are
  capped at 37 characters. The Caravan account uses a slot that leaves an existing Pretendo
  account alone (unverified).
- **Milestones (k11).** M0: build the branch for Windows, then trace with synthetic identity
  files and a stub login server. M1: run Pretendo's open-source stack locally, or a stub of
  its helper services.
- **Direct play between players (k12).** Inferred from the server source, never captured.
  Confirm at M1.
- **Same Wi-Fi (k13).** The node answers with the address that matches the client's network.
- **Added requirements (k14).** Everyone on game update 1.3.0; region mix to be tested;
  passworded halls may not work; port-only cheats are off during online play; back up the
  save before first online play.
