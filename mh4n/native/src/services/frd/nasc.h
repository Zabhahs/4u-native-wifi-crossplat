// Derived from Azahar src/core/hw/unique_data.h at 303e667317e0835d6725b4bbde7d26685005edc0 (GPL-2.0-or-later: it
// says "GPLv2 or any later version"): the layouts of LocalFriendCodeSeed_B and SecureInfo_A.
// Copyright 2025-2026 Citra Emulator Project / Azahar Emulator Project
//
// The player's online identity, and the login request to the account server (NASC) that the console's friends module
// makes for a game: a form POST answered with a token and the address of the game's server. The fields and the
// answers are those of the NASC-Server page of the NintendoClients wiki (docs/pretendo/research has the notes).
//
// The identity is the player's own console's, in the folder `online` of the user folder:
//   LocalFriendCodeSeed_B   as dumped from the console (nand:/rw/sys), 0x110 bytes
//   SecureInfo_A            as dumped from the console (nand:/rw/sys), 0x111 bytes; only its serial number is used
//   account.ini             `key = value` lines, `#` and `;` comment lines:
//                             nasc_url = https://...    the login address
//                             mac      = 0123456789ab   the console's Wi-Fi MAC address
//                             pid      = 1234567890     the friends account's principal id
//                             password = 16 characters  its NEX password
//                             pid_hmac = 8 characters   its PID HMAC
// All of it is secret: nothing here logs a value or puts one into an error message.
// shortcut: the account must exist (made on the console), add the registration request when a player without one
// must be able to start here.
#pragma once

#include <array>
#include <optional>
#include <string>

#include "mh4n/https_post.h"
#include "mh4n/types.h"

namespace mh4n::frd {

struct OnlineIdentity {
    std::array<u8, 0x110> friend_code_seed{};  // LocalFriendCodeSeed_B
    std::string serial;                        // without the check digit printed on the console
    std::string mac;                           // 12 lower-case hexadecimal digits
    u32 pid = 0;
    std::string password;
    std::string pid_hmac;
    std::string nasc_url;
};

// Nothing, and what is missing or wrong in *error, unless every part is there and well formed.
std::optional<OnlineIdentity> LoadOnlineIdentity(const std::string& folder, std::string* error);

// The friend code of a principal id: the id, under 7 bits of the SHA-1 of its bytes.
u64 FriendCode(u32 pid);

// What the login says about the game and the console, besides the identity.
struct NascLogin {
    u64 title_id = 0;
    u32 game_server_id = 0;
    std::u16string in_game_name;
    std::u16string device_name;
    std::string device_time;  // yymmddHHMMSS
    u32 region = 0;
    u32 language = 0;
};

HttpsRequest MakeLoginRequest(const OnlineIdentity& identity, const NascLogin& login);

// NASC's own codes are 1 (success) to 153; this one stands for "no usable answer" (no connection, not NASC, or its
// code "null"). It fits a result code's description, which GetLastResponseResult uses.
inline constexpr u32 kNascNoAnswer = 999;

// The reply of GetGameAuthenticationData, as the game reads it (libctru's GameAuthenticationData).
struct GameAuthenticationData {
    u32 nasc_result = kNascNoAnswer;
    u32 http_status = 0;
    char server_address[0x20] = {};
    u16 server_port = 0;
    u8 padding[6] = {};
    char auth_token[0x100] = {};  // still encoded: the server checks the text it gave
    u64 server_time = 0;          // NEX DateTime
};
static_assert(sizeof(GameAuthenticationData) == 0x138);

GameAuthenticationData ParseLoginResponse(const HttpsResponse& response);

}  // namespace mh4n::frd
