# Getting pid, password and pid_hmac from your own 3DS

Researched 2026-12-28. **Nothing here has been run on a console.** The layout comes from documentation and source that
agree with each other. "Unverified" marks the rest.

All three values are in one file of the friends module's save: `/<local account id>/account`. For Pretendo that is
`/2/account` (NASC environment byte 1). `/1/account` is the Nintendo account: do not use it.
Sources: Nimbus writes the Pretendo HMAC to `/2/account` of save `0x10032` at offset `0x42`
([repair.cpp](https://github.com/PretendoNetwork/nimbus/blob/master/app/source/repair.cpp), local `app/source/repair.cpp:62-82`)
and uses account id = environment + 1, with Test (1) for Pretendo (`MainUI.cpp:782-790`, `common.hpp:15-18`).

## Recommended route: GodMode9, read only

It sends nothing to any server and writes nothing to NAND.

1. On the 3DS, set Nimbus to Pretendo and open the friend list online once, so the account exists and is saved.
2. Boot GodMode9 (hold START at power-on with Luma3DS).
3. Open `SYSNAND CTRNAND > data > <the 32-character folder> > sysdata > 00010032`.
4. Press A on `00000000`, choose `Mount as DISA image`, then enter it.
5. Press A on `partitionA.bin`, choose `Copy to 0:/gm9/out`. Do not grant any write permission to NAND.
6. Power off, move `gm9/out/partitionA.bin` to the PC and run the script below on it.
7. Copy the values from the block with `env=1` into `online/account.ini`, with
   `nasc_url = https://nasc.pretendo.cc/ac`.
8. Delete `partitionA.bin` from the SD card and the PC: it holds the password and your friend list.

The save path is from [3dbrew Savegames](https://www.3dbrew.org/wiki/Savegames) and
[System SaveData](https://www.3dbrew.org/wiki/System_SaveData) (`0x00010032` = friends). The menu steps are the ones
Pretendo documents for another system save (`00010034`,
[network-dumps](https://pretendo.network/docs/network-dumps), source `website/content/docs/network-dumps.md`, section
"SpotPass > 3DS"). Using them on `00010032` is an inference (unverified).

GodMode9 shows the save's inner filesystem only as the raw `partitionA.bin`, not as files, so the script finds the
records by their magic. They are far smaller than a filesystem block, so they should not be split (unverified).

```python
# python3 friends.py partitionA.bin     prints secrets: do not paste the output anywhere
import struct, sys

def records(data, magic, size):
    at = data.find(magic + struct.pack("<I", 0x20101021))
    while at >= 0:
        if at + size <= len(data):
            yield data[at:at + size]
        at = data.find(magic + struct.pack("<I", 0x20101021), at + 1)

def text(raw):
    return raw.decode("utf-16-le", "replace").split("\0")[0]

data = open(sys.argv[1], "rb").read()
for r in records(data, b"FPAC", 0x58):
    local, pid = struct.unpack_from("<II", r, 0x10)
    print(f"account {local} env={r[0x54]}\npid = {pid}\npassword = {text(r[0x20:0x42])}\npid_hmac = {text(r[0x42:0x54])}\n")
for r in records(data, b"FPMD", 0xA2):
    print(f"mydata: mac = {text(r[0x68:0x82])}  serial = {text(r[0x82:0xA2])}")
```

`mydata` also gives the `mac` line of `account.ini`. It has no account id in it: if there are several, take the one whose
serial matches your console (all of one console's should agree). If two `env=1` blocks differ, one may be a stale copy
(unverified): take the one whose pid matches the homebrew route below.

## File layout

All integers little-endian, strings UTF-16LE with a terminating NUL. Source:
[3dbrew FRD Savegame](https://www.3dbrew.org/wiki/FRD_Savegame). A second implementation reads the same offsets:
[zaksabeast/3ds-friends-sysmodule](https://github.com/zaksabeast/3ds-friends-sysmodule), `src/frd/save/account.rs:44-53`
(it opens `/1/account`, `src/frd/context.rs:87`).

`/<id>/account`

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | magic `FPAC` |
| 0x04 | 4 | version `0x20101021` |
| 0x08 | 8 | padding |
| 0x10 | 4 | local account id |
| 0x14 | 4 | **principal id (pid)** |
| 0x18 | 8 | local friend code |
| 0x20 | 0x22 | **NEX password**, 16 characters |
| 0x42 | 0x12 | **PID HMAC**, 8 characters |
| 0x54 | 1 | NASC environment: 0 production, 1 test (Pretendo), 2 development |
| 0x55 | 1 | server type letter |
| 0x56 | 1 | server type number |
| 0x57 | 1 | padding |

Also: `/config` is magic `FPCF`, version, 8 bytes padding, current local account id at 0x10. `/<id>/mydata` is magic
`FPMD`, with the MAC (12 characters) at 0x68 and the serial without check digit (15 characters) at 0x82.

**Is the PID HMAC stored or computed?** Stored. The server computes it as HMAC-SHA256 of the decimal pid under a secret
server key, mapped to 8 printable characters, and hands it out at account creation
(PretendoNetwork/friends `nex/account-management/nintendo_create_account.go:31-50`; account
`src/models/nex-account.ts:80-86`). The console cannot compute it, and neither can the port.

## Alternatives

**Homebrew, pid and password only.** The friends service returns both (`FRD_GetMyFriendKey`, `FRD_GetMyPassword`,
[libctru frd.c](https://github.com/devkitPro/libctru/blob/master/libctru/source/services/frd.c);
[3dbrew Friend Services](https://www.3dbrew.org/wiki/Friend_Services)). Pretendo's network-dumps page links
[get_3ds_pid_password.3dsx](https://9net.org/~stary/get_3ds_pid_password.3dsx), which writes `nex-keys.txt` to the SD
card. Its source was not found or checked. Run it with Pretendo active, as it reads the loaded account. It does not give
`pid_hmac`, so it serves as a cross-check of the route above. Do not use tools that send these values to a third party
(for example `aeryli/protarium-connect-3ds` posts them to its own server).

**Pretendo's repair endpoint (not recommended).** `POST https://api.pretendo.cc/v1/repair-uidhmac` with `pid` and
`password` returns `uidhmac` (Nimbus `MainUI.cpp:332-430`; account
`src/services/api/routes/v1/repair-uidhmac.ts:13-64`). In the public source it recomputes the same HMAC and saves it on
the server, so it should match what the console has. It is meant for Nimbus, it changes server data, and whether
production runs this code is unverified.

**Azahar.** Its built-in friends service is a stub with no account loader (`src/core/hle/service/frd/frd.cpp:89-95`,
`GetMyPassword` unimplemented in `frd_u.cpp:29`). With "Enable required LLE modules" on (`configure_system.ui:79-85`,
`service.cpp:84`) the real friends module runs, and its save is plain files at
`<azahar user>/nand/data/00000000000000000000000000000000/sysdata/00010032/00000000/2/account`
(path format from `src/core/file_sys/archive_systemsavedata.cpp:23-34`; the file there is unverified). ArticSetupTool
copies `SecureInfo`, `LocalFriendCodeSeed` and `movable.sed` (`plugin/sources/ArticFunctions.cpp:617`), and we found no
copy of the friends save. So an account there is one made inside Azahar, not the console's.

**Registering a fresh account from the port (not recommended).** What the public account server does:

- NASC `LOGIN` with title id `0004013000003202`, `passwd` set, and no `userid` or `uidhmac` creates a NEX account: random
  pid, the given password, an HMAC, a friend code, and links it to the device
  (PretendoNetwork/account `src/middleware/nasc.ts:184-249`).
- The reply holds only `locator`, `retry`, `returncd`, `token`, `datetime`: **no pid, no HMAC**
  (`src/services/nasc/routes/ac.ts:96-102`).
- The client gets them from the friends server: `NintendoCreateAccount` with `AccountExtraInfo` carrying that token
  returns pid and HMAC (friends `nintendo_create_account.go:17-60`, `utility/authentication.go:19-53`).

So the port would need the friends protocol, and each try makes another account tied to your console. The login used for
that friends connection (probably `guest`, `globals/account_details_by_username.go:24`) is unverified.

## Unverified

- The whole GodMode9 route and script on real hardware.
- Whether Pretendo's live servers behave as the public source says.
- Whether the port's login also needs the server type bytes (0x55, 0x56) from your account file.
- Ban risk: using your console identity from a port is the risk described in the README; extracting does not change it.
