// See nasc.h.
#include "nasc.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

#include <fmt/format.h>

#include "../../common/utf8.h"
#include "../nwm/uds_crypto.h"

namespace mh4n::frd {

namespace {

constexpr std::size_t kSecureInfoSize = 0x111;
constexpr std::size_t kSerialOffset = 0x102;  // after the signature, the region and an unknown byte
constexpr std::size_t kSerialSize = 0xF;
constexpr std::string_view kFpdVersion = "0010";  // the friends module of system version 11.16 and later

constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-";

// Base64 with NASC's characters: `.` for `+`, `-` for `/`, `*` for `=`.
std::string Encode(std::span<const u8> in) {
    std::string out;
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const std::size_t left = in.size() - i;
        const u32 v = in[i] << 16 | (left > 1 ? in[i + 1] << 8 : 0) | (left > 2 ? in[i + 2] : 0);
        out += kBase64[v >> 18];
        out += kBase64[v >> 12 & 63];
        out += left > 1 ? kBase64[v >> 6 & 63] : '*';
        out += left > 2 ? kBase64[v & 63] : '*';
    }
    return out;
}

std::optional<std::string> Decode(std::string_view in) {
    if (in.size() % 4 != 0) return std::nullopt;
    for (int i = 0; i < 2 && in.ends_with('*'); ++i) in.remove_suffix(1);
    std::string out;
    u32 bits = 0;
    int count = 0;
    for (const char c : in) {
        const std::size_t value = kBase64.find(c);
        if (value == std::string_view::npos) return std::nullopt;
        bits = bits << 6 | static_cast<u32>(value);
        count += 6;
        if (count >= 8) {
            count -= 8;
            out += static_cast<char>(bits >> count);
        }
    }
    return out;
}

std::string Utf16Bytes(const std::u16string& text) {  // little-endian
    std::string bytes;
    for (const char16_t unit : text) {
        bytes += static_cast<char>(unit);
        bytes += static_cast<char>(unit >> 8);
    }
    return bytes;
}

// The whole text as a number.
template <class T>
bool ParseNumber(std::string_view text, T* value, int base = 10) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *value, base);
    return error == std::errc() && end == text.data() + text.size();
}

std::optional<std::vector<u8>> ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    return std::vector<u8>(std::istreambuf_iterator<char>(file), {});
}

std::string_view Trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

bool Printable(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return c > ' ' && c <= '~'; });
}

// The fields of a form, percent-decoded.
std::map<std::string, std::string, std::less<>> ParseForm(std::string_view body) {
    std::map<std::string, std::string, std::less<>> fields;
    body = Trim(body);
    while (!body.empty()) {
        const std::string_view field = body.substr(0, body.find('&'));
        body.remove_prefix(std::min(field.size() + 1, body.size()));
        const std::size_t equals = field.find('=');
        if (equals == std::string_view::npos) continue;
        std::string value;
        for (std::size_t i = equals + 1; i < field.size(); ++i) {
            u8 byte = 0;
            if (field[i] == '%' && i + 2 < field.size() && ParseNumber(field.substr(i + 1, 2), &byte, 16)) {
                value += static_cast<char>(byte);
                i += 2;
            } else {
                value += field[i];
            }
        }
        fields[std::string(field.substr(0, equals))] = std::move(value);
    }
    return fields;
}

// yyyymmddHHMMSS as a NEX DateTime.
bool ParseServerTime(std::string_view text, u64* time) {
    u64 year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (text.size() != 14 || !ParseNumber(text.substr(0, 4), &year) || !ParseNumber(text.substr(4, 2), &month) ||
        !ParseNumber(text.substr(6, 2), &day) || !ParseNumber(text.substr(8, 2), &hour) ||
        !ParseNumber(text.substr(10, 2), &minute) || !ParseNumber(text.substr(12, 2), &second)) {
        return false;
    }
    *time = second | minute << 6 | hour << 12 | day << 17 | month << 22 | year << 26;
    return true;
}

}  // namespace

std::optional<OnlineIdentity> LoadOnlineIdentity(const std::string& folder, std::string* error) {
    const auto fail = [error](std::string what) {
        *error = std::move(what);
        return std::nullopt;
    };
    const std::filesystem::path base = utf8::PathFromUtf8(folder);
    OnlineIdentity identity;

    const auto seed = ReadFile(base / "LocalFriendCodeSeed_B");
    if (!seed) return fail("LocalFriendCodeSeed_B is missing");
    if (seed->size() != identity.friend_code_seed.size()) return fail("LocalFriendCodeSeed_B is not 272 bytes long");
    std::copy(seed->begin(), seed->end(), identity.friend_code_seed.begin());
    if (std::all_of(seed->begin() + 0x108, seed->end(), [](u8 byte) { return byte == 0; })) {
        return fail("LocalFriendCodeSeed_B holds no seed");
    }

    const auto secure_info = ReadFile(base / "SecureInfo_A");
    if (!secure_info) return fail("SecureInfo_A is missing");
    if (secure_info->size() != kSecureInfoSize) return fail("SecureInfo_A is not 273 bytes long");
    const char* serial = reinterpret_cast<const char*>(secure_info->data()) + kSerialOffset;
    identity.serial.assign(serial, std::find(serial, serial + kSerialSize, '\0'));
    // The first letter is the console's model.
    if (identity.serial.empty() || std::string_view("CSAYQN").find(identity.serial[0]) == std::string_view::npos ||
        !Printable(identity.serial)) {
        return fail("SecureInfo_A holds no 3DS serial number");
    }

    const auto text = ReadFile(base / "account.ini");
    if (!text) return fail("account.ini is missing");
    std::map<std::string, std::string, std::less<>> account;
    std::string_view rest(reinterpret_cast<const char*>(text->data()), text->size());
    while (!rest.empty()) {
        const std::string_view whole = rest.substr(0, rest.find('\n'));
        rest.remove_prefix(std::min(whole.size() + 1, rest.size()));
        const std::string_view line = Trim(whole);
        const std::size_t equals = line.find('=');
        if (line.starts_with('#') || line.starts_with(';') || equals == std::string_view::npos) continue;
        account[std::string(Trim(line.substr(0, equals)))] = Trim(line.substr(equals + 1));
    }

    identity.nasc_url = account["nasc_url"];
    if (!identity.nasc_url.starts_with("https://") || !Printable(identity.nasc_url)) {
        return fail("account.ini: nasc_url is not an https:// address");
    }
    for (const char c : account["mac"]) {
        if (c != ':' && c != '-') identity.mac += c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    if (identity.mac.size() != 12 || identity.mac.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return fail("account.ini: mac is not 12 hexadecimal digits");
    }
    if (!ParseNumber(account["pid"], &identity.pid) || identity.pid == 0) {
        return fail("account.ini: pid is not a principal id");
    }
    identity.password = account["password"];
    if (identity.password.size() != 16 || !Printable(identity.password)) {
        return fail("account.ini: password is not 16 characters long");
    }
    identity.pid_hmac = account["pid_hmac"];
    if (identity.pid_hmac.size() != 8 || !Printable(identity.pid_hmac)) {
        return fail("account.ini: pid_hmac is not 8 characters long");
    }
    return identity;
}

u64 FriendCode(u32 pid) {
    u8 bytes[4];
    std::memcpy(bytes, &pid, sizeof(bytes));  // little-endian (ipc.h asserts the host's)
    return static_cast<u64>(nwm::Sha1(bytes, sizeof(bytes))[0] >> 1) << 32 | pid;
}

HttpsRequest MakeLoginRequest(const OnlineIdentity& identity, const NascLogin& login) {
    // The product code and the version of the two games the port runs (config/versions.json).
    const bool usa = login.title_id == 0x0004000000126300, eur = login.title_id == 0x0004000000126100;
    const std::string game_id = fmt::format("{:08X}", login.game_server_id);

    HttpsRequest request;
    request.url = identity.nasc_url;
    request.headers = {{"X-GameId", game_id},
                       {"User-Agent", fmt::format("CTR FPD/{}", kFpdVersion)},
                       {"Content-Type", "application/x-www-form-urlencoded"}};
    const auto add = [&request](std::string_view name, std::string_view value) {
        if (!request.body.empty()) request.body += '&';
        request.body += name;
        request.body += '=';
        for (const char c : Encode({reinterpret_cast<const u8*>(value.data()), value.size()})) {
            if (c == '*') {
                request.body += "%2A";  // as the console writes it
            } else {
                request.body += c;
            }
        }
    };
    add("gameid", game_id);
    add("sdkver", "000000");  // always, whatever version the game gives
    add("titleid", fmt::format("{:016X}", login.title_id));
    add("gamecd", usa ? "BFGE" : eur ? "BFGP" : "----");
    add("gamever", usa ? "0430" : eur ? "0410" : "0000");
    add("mediatype", "1");  // a digital copy: a game card's request carries the card's own id, which the port lacks
    add("makercd", "08");   // Capcom
    add("unitcd", "2");
    add("macadr", identity.mac);
    add("bssid", "000000000000");
    add("apinfo", "01:0000000000");
    add("fcdcert", {reinterpret_cast<const char*>(identity.friend_code_seed.data()), identity.friend_code_seed.size()});
    add("devname", Utf16Bytes(login.device_name));
    add("servertype", "L1");
    add("fpdver", kFpdVersion);
    add("devtime", login.device_time);
    add("lang", fmt::format("{:02X}", login.language));
    add("region", fmt::format("{:02X}", login.region));
    add("csnum", identity.serial);
    add("uidhmac", identity.pid_hmac);
    add("userid", std::to_string(identity.pid));
    add("action", "LOGIN");
    add("ingamesn", Utf16Bytes(login.in_game_name));
    return request;
}

GameAuthenticationData ParseLoginResponse(const HttpsResponse& response) {
    GameAuthenticationData failed;
    failed.http_status = static_cast<u32>(response.status);
    if (response.status != 200) return failed;

    auto fields = ParseForm(response.body);
    const auto decoded = [&fields](std::string_view name) {
        const auto it = fields.find(name);
        return it == fields.end() ? std::string() : Decode(it->second).value_or(std::string());
    };
    u32 code = 0;
    if (!ParseNumber(decoded("returncd"), &code) || code == 0 || code > kNascNoAnswer) return failed;
    if (code != 1) {
        failed.nasc_result = code;
        ParseServerTime(decoded("datetime"), &failed.server_time);
        return failed;
    }

    GameAuthenticationData data = failed;
    data.nasc_result = code;
    const std::string locator = decoded("locator");
    const std::size_t colon = locator.find(':');
    const std::string& token = fields["token"];
    if (colon == std::string::npos || colon == 0 || colon >= sizeof(data.server_address) ||
        !ParseNumber(std::string_view(locator).substr(colon + 1), &data.server_port) || data.server_port == 0 ||
        token.size() >= sizeof(data.auth_token) || Decode(token).value_or(std::string()).empty() ||
        !ParseServerTime(decoded("datetime"), &data.server_time)) {
        return failed;
    }
    std::copy_n(locator.begin(), colon, data.server_address);
    std::copy(token.begin(), token.end(), data.auth_token);
    return data;
}

}  // namespace mh4n::frd
