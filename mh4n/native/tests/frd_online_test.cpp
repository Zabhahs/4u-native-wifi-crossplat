// The online login of frd:u (services/frd): the identity's files, the request to the account server (NASC) and its
// answers, and the commands as the game sends them, with a made-up account and a transport in place of HTTPS.
// The base64 vectors are those of the NASC-Server page of the NintendoClients wiki, or standard ones (RFC 4648)
// with NASC's characters.
#include <doctest/doctest.h>

#if !__has_include("recomp.h")
TEST_CASE("frd_online_test needs recomp.h (the repository around native/)" * doctest::skip()) {}
#else

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../src/services/frd/nasc.h"
#include "mh4n/clock.h"
#include "mh4n/https_post.h"
#include "mh4n/ipc.h"
#include "mh4n/log.h"
#include "mh4n/options.h"
#include "mh4n/registry.h"
#include "mh4n/runtime.h"
#include "../src/cpu/recomp_c.h"  // last: it defines macros

using namespace mh4n;

namespace {

// ---- a made-up identity ----------------------------------------------------------------------------------

constexpr const char* kPassword = "Ab=;#cdefghijkl!";
constexpr const char* kPidHmac = "h#m=a;c!";
constexpr u32 kPid = 1234567890;

std::string FakeSeed() {
    std::string bytes(0x110, '\0');
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<char>(i * 7);
    return bytes;
}
std::string FakeSecureInfo(const std::string& serial = "CWT00000001") {
    std::string bytes(0x111, '\0');
    bytes.replace(0x102, serial.size(), serial);
    return bytes;
}
std::string FakeAccount() {
    return std::string("# a made-up account\r\n[Account]\r\nnasc_url = https://nasc.invalid/ac\r\n"
                       "mac = 00:09:BF:01:02:03\r\npid = 1234567890\r\npassword = ") +
           kPassword + "\r\npid_hmac=" + kPidHmac + "\r\n";
}

struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 ("mh4n_frd_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { std::filesystem::create_directories(path / "online"); }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    void Write(const std::string& name, const std::string& bytes) const {
        std::ofstream(path / name, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    void WriteIdentity() const {
        Write("online/LocalFriendCodeSeed_B", FakeSeed());
        Write("online/SecureInfo_A", FakeSecureInfo());
        Write("online/account.ini", FakeAccount());
    }
    std::string Online() const { return (path / "online").string(); }
};

std::string Replace(std::string text, const std::string& from, const std::string& to) {
    REQUIRE(text.find(from) != std::string::npos);
    return text.replace(text.find(from), from.size(), to);
}

// The value of a field of a form as it was written.
std::string Field(const std::string& body, const std::string& name) {
    const std::string all = "&" + body + "&";
    const std::size_t at = all.find("&" + name + "=");
    if (at == std::string::npos) return "(none)";
    const std::size_t start = at + name.size() + 2;
    return all.substr(start, all.find('&', start) - start);
}

// "35.163.2.89:40460", "0", "001", "20220118105037", as the wiki's response has them
constexpr const char* kToken = "Zm9v.-9vYmFyZm9vYmFy.g**";
const std::string kSuccess = std::string("locator=MzUuMTYzLjIuODk6NDA0NjA*&retry=MA**&returncd=MDAx&token=") + kToken +
                             "&datetime=MjAyMjAxMTgxMDUwMzc*";
constexpr u64 kSuccessTime = 37ull | 50ull << 6 | 10ull << 12 | 18ull << 17 | 1ull << 22 | 2022ull << 26;

}  // namespace

TEST_CASE("nasc: the identity is read from the console's files, and each thing wrong with them is named") {
    Folder folder;
    std::string error;
    CHECK_FALSE(frd::LoadOnlineIdentity((folder.path / "nowhere").string(), &error));
    CHECK(error == "LocalFriendCodeSeed_B is missing");

    folder.WriteIdentity();
    const auto identity = frd::LoadOnlineIdentity(folder.Online(), &error);
    REQUIRE_MESSAGE(identity, error);
    CHECK(std::memcmp(identity->friend_code_seed.data(), FakeSeed().data(), 0x110) == 0);
    CHECK(identity->serial == "CWT00000001");
    CHECK(identity->mac == "0009bf010203");
    CHECK(identity->pid == kPid);
    CHECK(identity->password == kPassword);
    CHECK(identity->pid_hmac == kPidHmac);
    CHECK(identity->nasc_url == "https://nasc.invalid/ac");

    const auto wrong = [&](const std::string& name, const std::string& bytes) {
        folder.WriteIdentity();
        folder.Write("online/" + name, bytes);
        error.clear();
        CHECK_FALSE(frd::LoadOnlineIdentity(folder.Online(), &error));
        CHECK(error.find(kPassword) == std::string::npos);
        return error;
    };
    CHECK(wrong("LocalFriendCodeSeed_B", FakeSeed() + "x") == "LocalFriendCodeSeed_B is not 272 bytes long");
    CHECK(wrong("LocalFriendCodeSeed_B", std::string(0x110, '\0')) == "LocalFriendCodeSeed_B holds no seed");
    CHECK(wrong("SecureInfo_A", "short") == "SecureInfo_A is not 273 bytes long");
    CHECK(wrong("SecureInfo_A", FakeSecureInfo("")) == "SecureInfo_A holds no 3DS serial number");
    CHECK(wrong("SecureInfo_A", FakeSecureInfo("X12")) == "SecureInfo_A holds no 3DS serial number");
    CHECK(wrong("account.ini", Replace(FakeAccount(), "https:", "http:")).find("nasc_url") != std::string::npos);
    CHECK(wrong("account.ini", Replace(FakeAccount(), "00:09", "00:0g")).find("mac") != std::string::npos);
    CHECK(wrong("account.ini", Replace(FakeAccount(), "1234567890", "12345678901")).find("pid ") != std::string::npos);
    CHECK(wrong("account.ini", Replace(FakeAccount(), "1234567890", "0")).find("pid ") != std::string::npos);
    CHECK(wrong("account.ini", Replace(FakeAccount(), kPassword, "short")).find("password") != std::string::npos);
    CHECK(wrong("account.ini", Replace(FakeAccount(), kPidHmac, "")).find("pid_hmac") != std::string::npos);
    std::filesystem::remove(folder.path / "online/account.ini");
    CHECK_FALSE(frd::LoadOnlineIdentity(folder.Online(), &error));
    CHECK(error == "account.ini is missing");
}

TEST_CASE("nasc: a friend code is the principal id under 7 bits of its SHA-1") {
    CHECK(frd::FriendCode(1234567890) == 5529535186);  // 0055-2953-5186
    CHECK(frd::FriendCode(1000000001) == 104079215105);
}

TEST_CASE("nasc: the login request has the console's fields, encoded as the console encodes them") {
    frd::OnlineIdentity identity;
    identity.friend_code_seed.fill(0xFF);
    identity.serial = "CWT00000001";
    identity.mac = "0009bf010203";
    identity.pid = kPid;
    identity.pid_hmac = "foobar";
    identity.password = kPassword;
    identity.nasc_url = "https://nasc.invalid/ac";
    frd::NascLogin login;
    login.title_id = 0x0004000000126300;
    login.game_server_id = 0x00030600;
    login.device_name = u"helloworld";
    login.device_time = "180623210145";
    login.language = 3;
    login.region = 2;
    HttpsRequest request = frd::MakeLoginRequest(identity, login);
    CHECK(request.url == "https://nasc.invalid/ac");
    CHECK(request.headers == std::vector<std::pair<std::string, std::string>>{
                                 {"X-GameId", "00030600"},
                                 {"User-Agent", "CTR FPD/0010"},
                                 {"Content-Type", "application/x-www-form-urlencoded"}});
    const std::string& body = request.body;
    // these are the wiki's own values, but for the MAC address
    CHECK(body.starts_with("gameid=MDAwMzA2MDA%2A&sdkver=MDAwMDAw&titleid="));
    CHECK(Field(body, "unitcd") == "Mg%2A%2A");
    CHECK(Field(body, "macadr") == "MDAwOWJmMDEwMjAz");
    CHECK(Field(body, "apinfo") == "MDE6MDAwMDAwMDAwMA%2A%2A");
    CHECK(Field(body, "devname") == "aABlAGwAbABvAHcAbwByAGwAZAA%2A");
    CHECK(Field(body, "servertype") == "TDE%2A");
    CHECK(Field(body, "devtime") == "MTgwNjIzMjEwMTQ1");
    CHECK(Field(body, "lang") == "MDM%2A");
    CHECK(Field(body, "region") == "MDI%2A");
    CHECK(Field(body, "action") == "TE9HSU4%2A");
    CHECK(body.ends_with("&ingamesn="));
    // and these are standard base64 with NASC's characters
    CHECK(Field(body, "uidhmac") == "Zm9vYmFy");
    CHECK(Field(body, "titleid") == "MDAwNDAwMDAwMDEyNjMwMA%2A%2A");
    std::string seed;
    for (int i = 0; i < 90; ++i) seed += "----";  // 270 bytes 0xFF, then two
    CHECK(Field(body, "fcdcert") == seed + "--8%2A");
    for (const char* name : {"gamecd", "gamever", "mediatype", "makercd", "bssid", "fpdver", "csnum", "userid"}) {
        CHECK_MESSAGE(Field(body, name).size() >= 4, name);
    }
    CHECK(Field(body, "passwd") == "(none)");  // it would ask for a new account
    CHECK(body.find("password") == std::string::npos);

    login.game_server_id = 0x0011D701;
    login.in_game_name = u"\u00FB\uBFFF";  // the bytes FB 00 FF BF
    request = frd::MakeLoginRequest(identity, login);
    CHECK(Field(request.body, "gameid") == "MDAxMUQ3MDE%2A");
    CHECK(Field(request.body, "ingamesn") == ".wD-vw%2A%2A");
}

TEST_CASE("nasc: the answers: the game's server, the server's errors, and what is no answer") {
    const frd::GameAuthenticationData good = frd::ParseLoginResponse({200, kSuccess + "\r\n"});
    CHECK(good.nasc_result == 1);
    CHECK(good.http_status == 200);
    CHECK(std::string(good.server_address) == "35.163.2.89");
    CHECK(good.server_port == 40460);
    CHECK(std::string(good.auth_token) == kToken);
    CHECK(good.server_time == kSuccessTime);
    // a server that percent-encodes
    CHECK(std::string(frd::ParseLoginResponse({200, Replace(kSuccess, "g**&", "g%2A%2a&")}).auth_token) == kToken);

    const auto fails = [](int status, const std::string& body, u32 code) {
        const frd::GameAuthenticationData data = frd::ParseLoginResponse({status, body});
        CHECK_MESSAGE(data.nasc_result == code, body);
        CHECK(data.http_status == static_cast<u32>(status));
        CHECK(data.server_address[0] == 0);
        CHECK(data.server_port == 0);
        CHECK(data.auth_token[0] == 0);
        return data.server_time;
    };
    // 109 (a malformed request) with the date of the wiki's example, 2022-01-19 09:21:41
    CHECK(fails(200, "retry=MA**&returncd=MTA5&datetime=MjAyMjAxMTkwOTIxNDE*", 109) ==
          (41ull | 21ull << 6 | 9ull << 12 | 19ull << 17 | 1ull << 22 | 2022ull << 26));
    fails(200, "retry=MQ**&returncd=MTAx", 101);  // maintenance
    fails(200, "retry=MQ**&returncd=MTAy", 102);  // banned
    fails(200, "retry=MQ**&returncd=MTEw", 110);  // no server for the game
    fails(200, "retry=MQ**&returncd=MTIx", 121);  // LocalFriendCodeSeed_B refused
    fails(200, "retry=MQ**&returncd=MTIy", 122);  // PID HMAC refused
    fails(200, "retry=MQ**&returncd=MTUw", 150);  // another serial number
    fails(200, "retry=MQ**&returncd=MTUy", 152);  // another game server id
    fails(200, "retry=MQ**&returncd=MTUz", 153);  // an old PID HMAC
    fails(200, "retry=MQ**&returncd=null&datetime=MjAyMjAxMTkwOTIxNDE*", 999);
    fails(0, "", 999);
    fails(200, "", 999);
    fails(200, "<html>a page</html>", 999);
    fails(502, kSuccess, 999);
    fails(200, Replace(kSuccess, "MDAx", "MDA"), 999);                       // not base64
    fails(200, Replace(kSuccess, "MzUuMTYzLjIuODk6NDA0NjA*", "MzUuMTYz"), 999);  // no port
    fails(200, Replace(kSuccess, "MzUuMTYzLjIuODk6NDA0NjA*", "YTo3MDAwMA**"), 999);  // a:70000
    fails(200, Replace(kSuccess, "MzUuMTYzLjIuODk6NDA0NjA*", "OjEyMw**"), 999);      // :123
    fails(200, Replace(kSuccess, "MzUuMTYzLjIuODk6NDA0NjA*",
                       "YWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWE6MTIz"), 999);  // a host of 32 characters
    fails(200, Replace(kSuccess, kToken, ""), 999);
    fails(200, Replace(kSuccess, kToken, std::string(256, 'A')), 999);  // no room for its NUL
    fails(200, Replace(kSuccess, "MjAyMjAxMTgxMDUwMzc*", "MjAyMg**"), 999);
}

// ---- the commands, from a guest ----------------------------------------------------------------------------

namespace {

// The transport every run here uses: what it was asked, and what it answers once `release` is set.
struct FakeServer {
    HttpsRequest asked;
    HttpsResponse answer;
    std::thread::id thread;
    std::atomic<bool> release{false};
    std::atomic<int> calls{0};
};
std::atomic<FakeServer*> g_server{nullptr};

MH4N_REGISTER(HttpsPost, "platform", [](const HttpsRequest& request) {
    FakeServer& server = *g_server;
    server.asked = request;
    server.thread = std::this_thread::get_id();
    ++server.calls;
    while (!server.release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return server.answer;
});

constexpr u32 kText = 0x00100000;
constexpr Result kTimeout = 0x09401BFE;

std::string Elf() {
    std::vector<u32> words(21 + 16, 0);  // ELF header (52 bytes), one program header (32), 0x40 bytes of text
    const u32 header[] = {0x464C457F, 0x00010101, 0, 0, 40u << 16 | 2, 1, kText, 52, 0, 0, 32u << 16 | 52, 1, 0,
                          1, 84, kText, kText, 0x40, 0x40, 5, 0x1000};
    std::copy(std::begin(header), std::end(header), words.begin());
    return {reinterpret_cast<const char*>(words.data()), words.size() * 4};
}

struct Guest {
    Runtime& rt;
    Handle frd = 0;
    explicit Guest(Runtime& runtime) : rt(runtime) {
        Write(Out(), "srv:");
        REQUIRE(Svc(0x2D, {0, Out()}, &frd) == kResultSuccess);
        frd = Call({ipc::MakeHeader(5, 4, 0), 0x3A647266, 'u', 5, 0}, 4)[3];  // "frd:u"
        REQUIRE(frd != 0);
    }
    u32 Out() const { return rt.MainThread()->stack_top - 0x3000; }
    Result Svc(u32 number, std::initializer_list<u32> in, u32* r1 = nullptr) {
        RCtx ctx{};
        int i = 0;
        for (const u32 value : in) ctx.r[i++] = value;
        ctx.r[14] = kText + 0x20;
        rt.Svc().CallSvc(ctx, number, kText + 0x11);
        if (r1 != nullptr) *r1 = ctx.r[1];
        return ctx.r[0];
    }
    void Write(u32 address, const std::string& text) {
        REQUIRE(rt.Memory().WriteBlock(address, text.c_str(), static_cast<u32>(text.size() + 1)));
    }
    std::vector<u32> Call(const std::vector<u32>& words, std::size_t reply) {
        const u32 command = CommandBufferAddress(*rt.MainThread());
        REQUIRE(rt.Memory().WriteBlock(command, words.data(), static_cast<u32>(words.size() * 4)));
        REQUIRE(Svc(0x32, {frd}) == kResultSuccess);
        std::vector<u32> got(reply);
        REQUIRE(rt.Memory().ReadBlock(got.data(), command, static_cast<u32>(reply * 4)));
        return got;
    }
    // A command whose answer is static buffer 0: its bytes, and 4 more that must be left alone (0xEE).
    std::vector<u8> CallStatic(const std::vector<u32>& words, u32 size, std::vector<u32>* reply = nullptr) {
        std::vector<u8> bytes(size + 4, 0xEE);
        REQUIRE(rt.Memory().WriteBlock(Out(), bytes.data(), size + 4));
        const u32 receive[2] = {ipc::StaticBufferDesc(size, 0), Out()};
        REQUIRE(rt.Memory().WriteBlock(CommandBufferAddress(*rt.MainThread()) +
                                           static_cast<u32>(ipc::StaticBufferDescriptorWord(0)) * 4, receive, 8));
        const std::vector<u32> got = Call(words, 6);
        CHECK(got[1] == kResultSuccess);
        if (reply != nullptr) *reply = got;
        REQUIRE(rt.Memory().ReadBlock(bytes.data(), Out(), size + 4));
        CHECK(bytes[size] == 0xEE);
        return bytes;
    }
    Handle NewEvent() {
        Handle event = 0;
        Svc(0x17, {0}, &event);
        return event;
    }
    Result Wait(Handle event, u32 ns) { return Svc(0x24, {event, 0, ns, 0}); }
    // RequestGameAuthentication, as the game sends it.
    u32 RequestLogin(Handle event) {
        return Call({0x00280244, 0x0011D701, 'H' | 'i' << 16, 0, 0, 0, 0, 0, 9, 11, ipc::CallingPidDesc(), 0,
                     ipc::CopyHandleDesc(1), event}, 2)[1];
    }
    // Waits for an event another host thread's work signals: the game's clock is a manual one here.
    bool WaitForHost(Handle event) {
        for (int i = 0; i < 10000; ++i) {
            if (Wait(event, 20000000) == kResultSuccess) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
};

// Boots a program whose main thread runs `body`; the lines that were logged.
std::string Run(const Folder& folder, const std::function<void(Guest&)>& body) {
    std::string logged;
    RuntimeConfig config;
    config.time = std::make_unique<ManualTimeSource>();
    auto runtime = std::make_unique<Runtime>(std::move(config));
    SetLogFilter(LogFilter(LogLevel::Debug));
    SetLogSink([&logged](const LogRecord& record) { logged += std::string(record.message) + "\n"; });
    folder.Write("program.elf", Elf());
    const Options options = ParseOptions("runner", {(folder.path / "program.elf").string(), "--ms", "100000000",
                                                    "--internet", "--user", folder.path.string()});
    REQUIRE_MESSAGE(options.ok(), options.error());
    runtime->SetMainThreadEntry([&](GuestThread&) {
        Guest guest(*runtime);
        body(guest);
        guest.Svc(0x03, {});  // ExitProcess
    });
    CHECK(runtime->Boot(options) == 0);
    runtime.reset();
    SetLogSink({});
    SetLogFilter(LogFilter(LogLevel::Info));
    return logged;
}

}  // namespace

TEST_CASE("frd:u --internet: login, account, game authentication, byte for byte") {
    Folder folder;
    folder.WriteIdentity();
    FakeServer server;
    server.answer = {200, kSuccess};
    g_server = &server;
    const std::string logged = Run(folder, [&](Guest& g) {
        CHECK(g.Call({0x00010000}, 3)[2] == 0);
        const Handle login = g.NewEvent();
        CHECK(g.Call({0x00030002, ipc::CopyHandleDesc(1), login}, 2)[1] == kResultSuccess);
        CHECK(g.Wait(login, 600000000) == kResultSuccess);
        CHECK(g.Call({0x00010000}, 3)[2] == 1);
        CHECK(g.Call({0x00230000}, 2)[1] == kResultSuccess);

        CHECK(g.Call({0x00050000}, 6) ==
              std::vector<u32>{ipc::MakeHeader(5, 5, 0), 0, kPid, 0, 0x499602D2, 1});  // 0055-2953-5186
        std::vector<u8> password = g.CallStatic({0x00100040, 17}, 17);
        CHECK(std::string(password.begin(), password.begin() + 17) == std::string(kPassword) + '\0');
        password = g.CallStatic({0x00100040, 4}, 4);  // a buffer too small for it
        CHECK(std::string(password.begin(), password.begin() + 4) == "Ab=;");

        const Handle event = g.NewEvent();
        CHECK(g.RequestLogin(event) == kResultSuccess);
        CHECK(g.Wait(event, 500000000) == kTimeout);  // the server has not answered, and the game runs on
        server.release = true;
        REQUIRE(g.WaitForHost(event));
        CHECK(server.thread != std::this_thread::get_id());
        CHECK(g.Call({0x00230000}, 2)[1] == kResultSuccess);

        std::vector<u8> expected(0x138, 0);
        expected[0] = 1;
        expected[4] = 200;
        std::memcpy(&expected[0x008], "35.163.2.89", 11);
        expected[0x028] = 40460 & 0xFF, expected[0x029] = 40460 >> 8;
        std::memcpy(&expected[0x030], kToken, std::strlen(kToken));
        std::memcpy(&expected[0x130], &kSuccessTime, 8);
        std::vector<u32> reply;
        std::vector<u8> data = g.CallStatic({0x00290000}, 0x138, &reply);
        data.resize(0x138);
        CHECK(data == expected);
        CHECK(reply[0] == ipc::MakeHeader(0x29, 1, 2));
        CHECK(reply[2] == ipc::StaticBufferDesc(0x138, 0));

        CHECK(g.Call({0x00040000}, 2)[1] == kResultSuccess);
        CHECK(g.Call({0x00010000}, 3)[2] == 0);
    });
    CHECK(server.calls == 1);
    CHECK(server.asked.url == "https://nasc.invalid/ac");
    CHECK(Field(server.asked.body, "gameid") == "MDAxMUQ3MDE%2A");
    CHECK(Field(server.asked.body, "ingamesn") == "SABpAA%2A%2A");
    CHECK(Field(server.asked.body, "userid") == "MTIzNDU2Nzg5MA%2A%2A");
    CHECK(Field(server.asked.body, "devtime").size() == 16);
    CHECK(logged.find("identity is loaded") != std::string::npos);
    CHECK(logged.find("unimplemented frd:u") == std::string::npos);
    for (const char* secret : {kPassword, kPidHmac, kToken, "CWT00000001", "0009bf010203"}) {
        CHECK_MESSAGE(logged.find(secret) == std::string::npos, "a secret was logged");
    }
}

TEST_CASE("frd:u --internet: a login that fails signals the event and says why") {
    Folder folder;
    folder.WriteIdentity();
    const auto fails = [&](HttpsResponse answer, u32 code) {
        FakeServer server;
        const u32 http = static_cast<u32>(answer.status);
        server.answer = std::move(answer);
        server.release = true;
        g_server = &server;
        Run(folder, [&](Guest& g) {
            const Handle event = g.NewEvent();
            CHECK(g.RequestLogin(event) == kResultSuccess);
            REQUIRE(g.WaitForHost(event));
            std::vector<u8> expected(0x138, 0);
            std::memcpy(&expected[0], &code, 4);
            std::memcpy(&expected[4], &http, 4);
            std::vector<u8> data = g.CallStatic({0x00290000}, 0x138);
            data.resize(0x138);
            CHECK(data == expected);
            const Result last = g.Call({0x00230000}, 2)[1];
            CHECK(IsError(last));
            CHECK(g.Call({0x00270040, last}, 3)[2] == 20000 + code);
        });
        CHECK(server.calls == 1);
    };
    fails({0, ""}, 999);
    fails({200, "retry=MQ**&returncd=MTIy"}, 122);
    fails({503, "busy"}, 999);
}

TEST_CASE("frd:u --internet: after a failure, a new Login is a success and so is the next request") {
    Folder folder;
    folder.WriteIdentity();
    FakeServer server;
    server.answer = {0, ""};
    server.release = true;
    g_server = &server;
    Run(folder, [&](Guest& g) {
        const Handle event = g.NewEvent(), login = g.NewEvent();
        g.RequestLogin(event);
        REQUIRE(g.WaitForHost(event));
        CHECK(IsError(g.Call({0x00230000}, 2)[1]));

        CHECK(g.Call({0x00030002, ipc::CopyHandleDesc(1), login}, 2)[1] == kResultSuccess);
        CHECK(g.Wait(login, 600000000) == kResultSuccess);
        CHECK(g.Call({0x00230000}, 2)[1] == kResultSuccess);

        server.answer = {200, kSuccess};
        g.RequestLogin(event);
        REQUIRE(g.WaitForHost(event));
        CHECK(g.Call({0x00230000}, 2)[1] == kResultSuccess);
        CHECK(g.CallStatic({0x00290000}, 0x138)[0] == 1);
    });
}

TEST_CASE("frd:u --internet: only the newest request's answer counts, and the one it replaces ends") {
    Folder folder;
    folder.WriteIdentity();
    for (const bool same_event : {false, true}) {
        // (shared with the transport's thread, which nothing waits for once its request is replaced)
        static FakeServer servers[2][2];
        FakeServer &old = servers[same_event][0], &newer = servers[same_event][1];
        old.answer = {0, ""};
        newer.answer = {200, kSuccess};
        Run(folder, [&](Guest& g) {
            const auto request = [&g](FakeServer& server, Handle event) {
                g_server = &server;
                g.RequestLogin(event);
                while (server.calls == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            };
            const Handle first = g.NewEvent(), second = same_event ? first : g.NewEvent();
            request(old, first);
            CHECK(g.Wait(first, 50000000) == kTimeout);
            request(newer, second);
            if (!same_event) CHECK(g.Wait(first, 0) == kResultSuccess);
            CHECK(g.Wait(second, 50000000) == kTimeout);

            newer.release = true;
            REQUIRE(g.WaitForHost(second));
            old.release = true;
            for (int i = 0; i < 20; ++i) {  // time for the late failure to arrive
                CHECK(g.Wait(first, 20000000) == kTimeout);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            CHECK(g.CallStatic({0x00290000}, 0x138)[0] == 1);
            CHECK(g.Call({0x00230000}, 2)[1] == kResultSuccess);
        });
    }
}

TEST_CASE("frd:u --internet: nobody is a friend, nothing happens, and requests that are refused still end") {
    Folder folder;
    folder.WriteIdentity();
    Run(folder, [&](Guest& g) {
        const u32 keys = g.Out() + 0x1000;
        const auto zeros = [](const std::vector<u8>& bytes) {
            return std::all_of(bytes.begin(), bytes.end() - 4, [](u8 byte) { return byte == 0; });
        };
        CHECK(zeros(g.CallStatic({0x00120042, 2, ipc::StaticBufferDesc(32, 0), keys}, 2 * 0x30)));
        CHECK(zeros(g.CallStatic({0x00130142, 44, 2, 2, 0, 0, ipc::StaticBufferDesc(32, 0), keys}, 44)));
        std::vector<u32> update(14, 7);
        update[0] = 0x001E02C2, update[12] = ipc::StaticBufferDesc(0x100, 2), update[13] = keys;
        CHECK(g.Call(update, 2) == std::vector<u32>{ipc::MakeHeader(0x1E, 1, 0), 0});
        const Handle notification = g.NewEvent();
        CHECK(g.Call({0x00200002, ipc::CopyHandleDesc(1), notification}, 2)[1] == kResultSuccess);
        std::vector<u32> reply;
        CHECK(zeros(g.CallStatic({0x00220040, 3}, 3 * 0x18, &reply)));
        CHECK(reply[0] == ipc::MakeHeader(0x22, 3, 2));
        CHECK(reply[2] == 0);
        CHECK(reply[3] == 0);  // the events
        CHECK(g.Wait(notification, 0) == kTimeout);
        CHECK(zeros(g.CallStatic({0x00330000}, 0x200)));
        CHECK(g.Call({0x00270040, 0}, 3)[2] == 0);
        CHECK(IsSuccess(g.Call({0x00230000}, 2)[1]));

        const Handle service = g.NewEvent();
        CHECK(g.Call({0x002A0204, 0x0011D701, 0, 0, 0, 0, 0, 9, 11, ipc::CallingPidDesc(), 0, ipc::CopyHandleDesc(1),
                      service}, 2)[1] == kResultSuccess);
        CHECK(g.Wait(service, 0) == kResultSuccess);
        CHECK(IsError(g.Call({0x00230000}, 2)[1]));
        const std::vector<u8> locator = g.CallStatic({0x002B0000}, 0x198);
        CHECK((locator[0] | locator[1] << 8) == 999);
        const Handle friended = g.NewEvent();
        CHECK(g.Call({0x00340046, 0x10, ipc::CopyHandleDesc(1), friended, ipc::StaticBufferDesc(0x200, 3), keys,
                      ipc::StaticBufferDesc(0x10, 4), keys}, 2)[1] == kResultSuccess);
        CHECK(g.Wait(friended, 0) == kResultSuccess);
    });
}

TEST_CASE("frd:u --internet without an identity: no request is made, and the game is told") {
    Folder folder;
    folder.WriteIdentity();
    folder.Write("online/SecureInfo_A", "");
    FakeServer server;
    g_server = &server;
    const std::string logged = Run(folder, [&](Guest& g) {
        CHECK(g.Call({0x00050000}, 6) == std::vector<u32>{ipc::MakeHeader(5, 5, 0), 0, 0, 0, 0, 0});
        const Handle event = g.NewEvent();
        CHECK(g.RequestLogin(event) == kResultSuccess);
        REQUIRE(g.WaitForHost(event));
        const std::vector<u8> data = g.CallStatic({0x00290000}, 0x138);
        CHECK((data[0] | data[1] << 8) == 999);
        CHECK(data[4] == 0);
    });
    CHECK(server.calls == 0);
    CHECK(logged.find("online play is off: SecureInfo_A is not 273 bytes long") != std::string::npos);
}

#endif
