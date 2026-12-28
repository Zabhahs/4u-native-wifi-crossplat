# Online Play: status and handoff

Last updated: 2026-12-28. Read this first, then the PRD.

## Goal in one paragraph

A device running this port hosts an Online Play node (a "Caravan"). A modded 3DS running the
stock MH4U picks Internet in the Gathering Hall and hunts with port players and other modded
3DS consoles on that node. No file is ever dumped from a console. Every install of the fork can
be a node, nodes list themselves with no server hosted by us, and each node signs its answers.
MH4U only.

## Where everything is

| What | Where |
|---|---|
| Requirements (the single PRD) | `docs/PRD-online-play-node.md`. Section 12 overrides earlier sections |
| This status file | `docs/ONLINE-PLAY-STATUS.md` |
| Findings, 79 entries, each marked tested / read in code / inferred | `docs/online-play-findings.md` on branch `claude/hopeful-wright-gm9cb0` |
| Research notes (call sequence, Pretendo architecture, protocol) | `docs/pretendo/research/` on branch `claude/hopeful-wright-gm9cb0` |
| Older PRD, superseded | `docs/pretendo/PRD.md` on branch `claude/hopeful-wright-gm9cb0` |
| Internet-mode code | Branch `claude/hopeful-wright-gm9cb0`, draft pull request 1 |
| PRD and this file | Branch `claude/online-play-node-prd`, draft pull request 2 |

Neither pull request is merged. A new session starts from `main` and sees none of this until
they are merged, or until it is told to fetch these two branches.

## Decisions made by the owner

1. No console dumps. The port makes its own identity and registers with the node on first contact.
2. The node checks nothing: no identity, certificate, serial, MAC or ban checks.
3. Every install can be a node. No approval list.
4. No lobby or directory hosted by us. Proposed: the public BitTorrent DHT. Same Wi-Fi uses
   broadcast. A typed address always works. Hosts may choose "unlisted".
5. Each node has its own signing key and signs its status answer. No shared key in the app.
6. Hosting is one switch, with UPnP port opening. PC first.
7. 3DS side: homebrew based on Pretendo's Nimbus patcher, named "Caravan Pass", with a separate
   "Caravan account". Needs custom firmware (Luma3DS).
8. MH4U only. No Generations, XX or MHGU.
9. The port is never pointed at Pretendo's live service (needs a dump; Pretendo may ban
   recompiled clients and the console whose identity is shown).
10. One code branch and one builder for the port: `claude/hopeful-wright-gm9cb0`.

## Done

- Research: how MH4U online works, Pretendo's server and patcher, what the port lacks.
- PRD written and corrected against the findings (section 12).
- On the code branch, off by default: real sockets (`--internet`), the game's login calls and a
  login-server client in `frd:u`, secure web requests on Windows and Android, a Multiplayer
  settings switch, in-session guards.

## Not done, and not verified

- Nothing has run with the game, a server or a console. Neither app has been built. Only
  Linux unit tests for the new code pass, as reported by the session that wrote it.
- That hunts run directly between players is inferred from server source, never observed.
- The DHT library on a 3DS, the 3DS accepting a node's certificate, the Caravan account slot,
  and router behaviour are all untested.

## Blocked on the owner

1. In the session "MH4U crossplay Pretendo integration", answer its question: "Does the
   no-dumps node direction replace the official Pretendo test?" It will not start until then.
2. Run the trace once step 2 below exists (needs the game and a Windows PC).

## Next steps, in order

Port, on branch `claude/hopeful-wright-gm9cb0`:

1. Port makes its own identity files, account ID and password on first use and sends the
   password in its first login. Console files stop being required.
2. Stub login server and UDP listener that log what arrives, for the trace.
3. Per-node certificate pin in place of system certificate checks. No "verification off" switch.
4. Settings: one node entry sets the login address and the address-check host.
5. Windows build steps the owner can follow.

Then the go/no-go: the owner runs the trace. If the game's own online code runs in the port,
continue. If not, stop and rethink.

## Workstreams for new sessions

One session per row. Give each the brief below plus "read `docs/ONLINE-PLAY-STATUS.md` and
`docs/PRD-online-play-node.md` first; report what was tested and what was not".

| # | Workstream | Start when | Brief |
|---|---|---|---|
| A | Port Internet mode | Now (after the owner's answer) | The five steps above, on `claude/hopeful-wright-gm9cb0`. Already has a session |
| B | Node server | After go/no-go. Reading and design may start now | From Pretendo's `monster-hunter-4-ultimate` (AGPL-3.0): one program with login server, game server, small friends server with account creation, local file storage, no checks. Ships as its own program beside the app. PRD N1-N7, section 12 "Node size" |
| C | Caravan Pass (3DS homebrew) | After B answers a login | From Nimbus (GPL-3.0): pick a node, rewrite the patch, reboot. Address limit 37 characters. Separate account slot. PRD H1-H5, section 12 "Homebrew". Needs a modded 3DS to test |
| D | Node list and signing | After B | DHT announce and lookup (`jech/dht`, MIT), signed status answer with the chat key, favourite and block. In the port first, then in C. PRD section 10, L1-L6 |
| E | Hosting switch and UPnP | After B | Start and stop the node from settings, open ports, clear message when UPnP fails. PRD N6, N7, P4 |

B, D and E touch the port's settings and startup code, so run them one after another or agree
file ownership first. C is a separate program and can run alongside.

## Open questions

See section 4 of `docs/online-play-findings.md` (12 questions, most blocking first). The first
four are answered by the trace.

## Rules for every session

- Never commit or share console identity values, account passwords, login tokens or traces.
  Traces can hold the player's name, account ID and token.
- Mark every claim as tested, read in code, or inferred.
- The repository is GPL-3.0-or-later with additional terms (`ADDITIONAL-TERMS`): keep the
  upstream credits and mark this fork as changed and unofficial. Pretendo's server code is
  AGPL-3.0. Licence questions are not settled here and are not legal advice.
