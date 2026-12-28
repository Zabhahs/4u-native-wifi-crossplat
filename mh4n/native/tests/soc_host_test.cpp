// Derived from Azahar src/core/hle/service/soc/soc_u.cpp at 5f3306d13cab40bbd5cf38f2cf3ae8b6e6eedca6
// (GPL-2.0-or-later: "GPLv2 or any later version"): the expected 3DS numbers and layouts.
// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
//
// soc:U with --internet: the translations of soc_host.h, and the host's sockets through the service's
// commands, on the loopback interface only. The offline host is other_services_test.cpp's. The programs are
// ELF files written by the test whose main thread runs a C++ function; time is the host's.
#include <doctest/doctest.h>

#if !__has_include("recomp.h")
TEST_CASE("soc_host_test needs recomp.h (the repository around native/)" * doctest::skip()) {}
#else

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "mh4n/internet_session.h"
#include "mh4n/ipc.h"
#include "mh4n/options.h"
#include "mh4n/runtime.h"
#include "mh4n/service.h"
#include "../src/services/soc/soc_host.h"

#ifdef _WIN32  // (after mh4n's headers: windows.h makes Yield a macro)
#include <winsock2.h>
#include <ws2tcpip.h>
#define MH4N_NETERR(name) WSA##name
#else
#include <netdb.h>
#include <poll.h>
#define MH4N_NETERR(name) name
#endif

#include "../src/cpu/recomp_c.h"  // last: it defines macros

using namespace mh4n;
namespace host = mh4n::soc::host;

namespace {

constexpr u32 kText = 0x00100000;
constexpr std::array<u8, 4> kLoopback = {127, 0, 0, 1}, kAny = {0, 0, 0, 0};
constexpr u32 kUdp = 2, kTcp = 1;
constexpr u32 kPollIn = 1, kPollOut = 8;  // the 3DS's bits
constexpr s32 kEAGAIN = -6, kECONNREFUSED = -14, kEINPROGRESS = -26, kENOPROTOOPT = -51, kENOTCONN = -56;

void Put16(std::vector<u8>& b, std::size_t at, u32 v) {
    b[at] = static_cast<u8>(v), b[at + 1] = static_cast<u8>(v >> 8);
}
void Put32(std::vector<u8>& b, std::size_t at, u32 v) {
    Put16(b, at, v & 0xFFFF), Put16(b, at + 2, v >> 16);
}

std::vector<u8> MakeElf() {
    std::vector<u8> b(52 + 32 + 0x40, 0);
    b[0] = 0x7F, b[1] = 'E', b[2] = 'L', b[3] = 'F', b[4] = 1, b[5] = 1, b[6] = 1;
    Put16(b, 16, 2), Put16(b, 18, 40), Put32(b, 20, 1), Put32(b, 24, kText);
    Put32(b, 28, 52), Put16(b, 40, 52), Put16(b, 42, 32), Put16(b, 44, 1);
    Put32(b, 52, 1);  // PT_LOAD
    Put32(b, 52 + 4, 84), Put32(b, 52 + 8, kText), Put32(b, 52 + 12, kText);
    Put32(b, 52 + 16, 0x40), Put32(b, 52 + 20, 0x40), Put32(b, 52 + 24, 5), Put32(b, 52 + 28, 0x1000);
    return b;
}

u32 CallSvc(Runtime& rt, u32 number, std::initializer_list<u32> in, u32* r1 = nullptr) {
    RCtx ctx{};
    int i = 0;
    for (const u32 value : in) ctx.r[i++] = value;
    ctx.r[14] = kText + 0x20;
    rt.Svc().CallSvc(ctx, number, kText + 0x11);
    if (r1 != nullptr) *r1 = ctx.r[1];
    return ctx.r[0];
}

std::vector<u8> InetAddr(u16 port, std::array<u8, 4> ip) {
    return {8, 2, static_cast<u8>(port >> 8), static_cast<u8>(port), ip[0], ip[1], ip[2], ip[3]};
}
u16 PortOf(const std::vector<u8>& address) {
    return static_cast<u16>(address[2] << 8 | address[3]);
}
std::vector<u8> Bytes(const std::string& text) {
    return {text.begin(), text.end()};
}

// The guest's side of soc:U: each function sends one command. Each one made has a session of its own.
struct Soc {
    Runtime& rt;
    Handle soc = 0;
    // scratch memory below the stack top (the stack is 0x4000 bytes)
    u32 in, in2, out, out2;

    explicit Soc(Runtime& runtime) : rt(runtime) {
        const u32 base = rt.MainThread()->stack_top - 0x3000;
        in = base, in2 = base + 0x400, out = base + 0x800, out2 = base + 0x600;
        Write(in, {'s', 'r', 'v', ':', 0});
        REQUIRE(CallSvc(rt, 0x2D, {0, in}, &soc) == kResultSuccess);
        u32 name[2] = {};
        std::memcpy(name, "soc:U", 5);
        soc = Call({ipc::MakeHeader(5, 4, 0), name[0], name[1], 5, 0}, 4)[3];
        REQUIRE(soc != 0);
    }
    void Init() {
        const auto init = Call({ipc::MakeHeader(1, 1, 4), 0x10000, ipc::CallingPidDesc(), 0, ipc::CopyHandleDesc(1), 0}, 2);
        REQUIRE(init[1] == kResultSuccess);
    }
    void Write(u32 address, const std::vector<u8>& bytes) {
        REQUIRE(rt.Memory().WriteBlock(address, bytes.data(), static_cast<u32>(bytes.size())));
    }
    std::vector<u8> Read(u32 address, std::size_t size) {
        std::vector<u8> bytes(size);
        REQUIRE(rt.Memory().ReadBlock(bytes.data(), address, static_cast<u32>(size)));
        return bytes;
    }
    std::vector<u32> Call(const std::vector<u32>& words, std::size_t reply) {
        const u32 command = CommandBufferAddress(*rt.MainThread());
        REQUIRE(rt.Memory().WriteBlock(command, words.data(), static_cast<u32>(words.size() * 4)));
        REQUIRE(CallSvc(rt, 0x32, {soc}) == kResultSuccess);
        std::vector<u32> got(reply);
        REQUIRE(rt.Memory().ReadBlock(got.data(), command, static_cast<u32>(reply * 4)));
        return got;
    }
    // The second word of the reply, after a result of success.
    s32 Ret(const std::vector<u32>& words) {
        const auto reply = Call(words, 3);
        REQUIRE(reply[1] == kResultSuccess);
        return static_cast<s32>(reply[2]);
    }
    void Receive(u32 id, u32 size, u32 address) {
        const u32 words[2] = {ipc::StaticBufferDesc(size, static_cast<u8>(id)), address};
        const u32 command = CommandBufferAddress(*rt.MainThread());
        REQUIRE(rt.Memory().WriteBlock(command + static_cast<u32>(ipc::StaticBufferDescriptorWord(id)) * 4, words, 8));
    }
    static u32 Fd(s32 fd) { return static_cast<u32>(fd); }

    s32 Socket(u32 type) { return Ret({ipc::MakeHeader(2, 3, 2), 2, type, 0, ipc::CallingPidDesc(), 0}); }
    s32 Close(s32 fd) { return Ret({ipc::MakeHeader(0xB, 1, 2), Fd(fd), ipc::CallingPidDesc(), 0}); }
    s32 Listen(s32 fd) { return Ret({ipc::MakeHeader(3, 2, 2), Fd(fd), 4, ipc::CallingPidDesc(), 0}); }
    s32 Shutdown(s32 fd, u32 how) { return Ret({ipc::MakeHeader(0xC, 2, 2), Fd(fd), how, ipc::CallingPidDesc(), 0}); }
    s32 Fcntl(s32 fd, u32 cmd, u32 arg) {
        return Ret({ipc::MakeHeader(0x13, 3, 2), Fd(fd), cmd, arg, ipc::CallingPidDesc(), 0});
    }
    // Bind (5) and Connect (6)
    s32 WithAddress(u16 command, s32 fd, const std::vector<u8>& address) {
        Write(in, address);
        const u32 size = static_cast<u32>(address.size());
        return Ret({ipc::MakeHeader(command, 2, 4), Fd(fd), size, ipc::CallingPidDesc(), 0, ipc::StaticBufferDesc(size, 0), in});
    }
    s32 Bind(s32 fd, const std::vector<u8>& address) { return WithAddress(5, fd, address); }
    s32 Connect(s32 fd, const std::vector<u8>& address) { return WithAddress(6, fd, address); }
    // Accept (4), GetSockName (0x17) and GetPeerName (0x18)
    s32 AddressOf(u16 command, s32 fd, std::vector<u8>* address) {
        Receive(0, 0x1C, out);
        const s32 ret = Ret({ipc::MakeHeader(command, 2, 2), Fd(fd), 0x1C, ipc::CallingPidDesc(), 0});
        *address = Read(out, 8);
        return ret;
    }
    u16 Port(s32 fd) {
        std::vector<u8> address;
        REQUIRE(AddressOf(0x17, fd, &address) == 0);
        return PortOf(address);
    }
    // SendToSingle; an empty address: none
    s32 Send(s32 fd, const std::vector<u8>& data, const std::vector<u8>& to = {}) {
        Write(in, data);
        if (!to.empty()) Write(in2, to);
        const u32 size = static_cast<u32>(data.size()), to_size = static_cast<u32>(to.size());
        return Ret({ipc::MakeHeader(0xA, 4, 6), Fd(fd), size, 0, to_size, ipc::CallingPidDesc(), 0,
                    ipc::StaticBufferDesc(size, 2), in, ipc::StaticBufferDesc(to_size, 1), in2});
    }
    // SendToMultiple: `to` holds addresses of `addr_len` bytes, one after the other
    s32 SendMultiple(s32 fd, const std::vector<u8>& data, const std::vector<u8>& to, u32 addr_len = 8) {
        Write(in, data), Write(in2, to);
        const u32 size = static_cast<u32>(data.size()), to_size = static_cast<u32>(to.size());
        return Ret({ipc::MakeHeader(0x20, 5, 6), Fd(fd), size, 0, addr_len, to_size, ipc::CallingPidDesc(), 0,
                    ipc::StaticBufferDesc(size, 2), in, ipc::StaticBufferDesc(to_size, 1), in2});
    }
    // SendToOther
    s32 SendMapped(s32 fd, const std::vector<u8>& data, const std::vector<u8>& to) {
        Write(in, data), Write(in2, to);
        const u32 size = static_cast<u32>(data.size()), to_size = static_cast<u32>(to.size());
        return Ret({ipc::MakeHeader(9, 4, 6), Fd(fd), size, 0, to_size, ipc::CallingPidDesc(), 0,
                    ipc::StaticBufferDesc(to_size, 1), in2, ipc::MappedBufferDesc(size, ipc::R), in});
    }
    // RecvFrom
    s32 Recv(s32 fd, std::vector<u8>* data, std::vector<u8>* from, u32 flags = 0) {
        Receive(0, 0x400, out), Receive(1, 0x1C, out2);
        const auto reply = Call({ipc::MakeHeader(8, 4, 2), Fd(fd), 0x400, flags, 0x1C, ipc::CallingPidDesc(), 0}, 4);
        REQUIRE(reply[1] == kResultSuccess);
        *data = Read(out, reply[3]);
        *from = Read(out2, 8);
        return static_cast<s32>(reply[2]);
    }
    // recvfrom_other
    s32 RecvMapped(s32 fd, std::vector<u8>* data, std::vector<u8>* from) {
        Receive(0, 0x1C, out2);
        const s32 ret = Ret({ipc::MakeHeader(7, 4, 4), Fd(fd), 0x400, 0, 0x1C, ipc::CallingPidDesc(), 0,
                             ipc::MappedBufferDesc(0x400, ipc::W), out});
        *data = Read(out, static_cast<std::size_t>(std::max(ret, 0)));
        *from = Read(out2, 8);
        return ret;
    }
    // Poll of one socket: the result and its revents
    std::pair<s32, u32> Poll(s32 fd, u32 events, s32 timeout) {
        std::vector<u8> bytes(12);
        Put32(bytes, 0, Fd(fd)), Put32(bytes, 4, events);
        Write(in, bytes);
        Receive(0, 12, out);
        const s32 ret = Ret({ipc::MakeHeader(0x14, 2, 4), 1, static_cast<u32>(timeout), ipc::CallingPidDesc(), 0,
                             ipc::StaticBufferDesc(12, 10), in});
        return {ret, Read(out, 12)[8]};
    }
    s32 SetOpt(s32 fd, u32 level, u32 opt, s32 value) {
        std::vector<u8> bytes(4);
        Put32(bytes, 0, static_cast<u32>(value));
        Write(in, bytes);
        return Ret({ipc::MakeHeader(0x12, 4, 4), Fd(fd), level, opt, 4, ipc::CallingPidDesc(), 0, ipc::StaticBufferDesc(4, 9), in});
    }
    std::pair<s32, s32> GetOpt(s32 fd, u32 level, u32 opt) {
        Receive(0, 4, out);
        const s32 ret = Ret({ipc::MakeHeader(0x11, 4, 2), Fd(fd), level, opt, 4, ipc::CallingPidDesc(), 0});
        s32 value = 0;
        std::memcpy(&value, Read(out, 4).data(), 4);
        return {ret, value};
    }
    // GetHostByName: the result, and the first address on success
    std::pair<s32, std::vector<u8>> HostByName(const std::string& name) {
        std::vector<u8> text = Bytes(name);
        text.push_back(0);
        Write(in, text);
        const u32 size = static_cast<u32>(text.size());
        Receive(0, 0x1A88, out);
        const s32 ret = Ret({ipc::MakeHeader(0xD, 2, 2), size, 0x1A88, ipc::StaticBufferDesc(size, 3), in});
        if (ret != 0) return {ret, {}};
        CHECK(Read(out, 5) == std::vector<u8>{2, 0, 4, 0, 1});  // AF_INET, 4 bytes, one address
        CHECK(Read(out + 8, text.size()) == text);
        return {ret, Read(out + 8 + 25 * 256, 4)};
    }
};

// Boots the ELF whose main thread runs `body` on soc:U; the host's time runs. A run that hangs ends after 20 s.
void Run(std::vector<std::string> extra, const std::function<void(Soc&)>& body) {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("mh4n_soc_host_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    const std::string elf = (dir / "program.elf").string();
    const std::vector<u8> bytes = MakeElf();
    std::ofstream(elf, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    bool finished = false;
    {
        Runtime runtime;
        runtime.SetMainThreadEntry([&](GuestThread&) {
            Soc soc(runtime);
            soc.Init();
            body(soc);
            finished = true;
            CallSvc(runtime, 0x03, {});
        });
        std::vector<std::string> args = {elf, "--ms", "20000"};
        args.insert(args.end(), extra.begin(), extra.end());
        const Options options = ParseOptions("runner", args);
        REQUIRE_MESSAGE(options.ok(), options.error());
        CHECK(runtime.Boot(options) == 0);
    }
    CHECK(finished);
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
}

}  // namespace

TEST_CASE("soc host: errors, lookup errors, poll bits and domains") {
    CHECK(host::TranslateError(MH4N_NETERR(EWOULDBLOCK)) == kEAGAIN);
    CHECK(host::TranslateError(MH4N_NETERR(EADDRINUSE)) == -3);
    CHECK(host::TranslateError(MH4N_NETERR(EADDRNOTAVAIL)) == -4);
    CHECK(host::TranslateError(MH4N_NETERR(ECONNREFUSED)) == kECONNREFUSED);
    CHECK(host::TranslateError(MH4N_NETERR(ECONNRESET)) == -15);
    CHECK(host::TranslateError(MH4N_NETERR(EHOSTUNREACH)) == -23);
    CHECK(host::TranslateError(MH4N_NETERR(EINPROGRESS)) == kEINPROGRESS);
    CHECK(host::TranslateError(MH4N_NETERR(EINVAL)) == -28);
    CHECK(host::TranslateError(MH4N_NETERR(ENETUNREACH)) == -40);
    CHECK(host::TranslateError(MH4N_NETERR(ENOTCONN)) == kENOTCONN);
    CHECK(host::TranslateError(MH4N_NETERR(ETIMEDOUT)) == -76);
    CHECK(host::TranslateError(99999) == -29);  // never positive: the guest would read a success

    CHECK(host::TranslateGaiError(EAI_AGAIN) == -302);
    CHECK(host::TranslateGaiError(EAI_FAMILY) == -303);
    CHECK(host::TranslateGaiError(EAI_NONAME) == -305);
    CHECK(host::TranslateGaiError(EAI_SOCKTYPE) == -307);
    CHECK(host::TranslateGaiError(EAI_FAIL) == -305);

    CHECK(host::PollToHost(0x40) == POLLRDNORM);
    CHECK(host::PollToHost(0x100) == POLLWRNORM);
    CHECK(host::PollFromHost(POLLRDNORM | POLLHUP) == (0x40 | 0x10));
    CHECK(host::PollFromHost(POLLWRNORM | POLLERR | POLLNVAL) == (0x100 | 0x8 | 0x20));

    const std::string from = "app.nintendowifi.net", to = "app.pretendo.cc";
    CHECK(host::ReplaceDomain("nncs1.app.nintendowifi.net", from, to) == "nncs1.app.pretendo.cc");
    CHECK(host::ReplaceDomain("app.nintendowifi.net", from, to) == "app.pretendo.cc");
    CHECK(host::ReplaceDomain("myapp.nintendowifi.net", from, to) == "myapp.nintendowifi.net");
    CHECK(host::ReplaceDomain("app.nintendowifi.net.example", from, to) == "app.nintendowifi.net.example");
    CHECK(host::ReplaceDomain("nncs1.app.nintendowifi.net", "", "") == "nncs1.app.nintendowifi.net");
}

TEST_CASE("soc:U --internet: a datagram goes round the loopback interface") {
    Run({"--internet"}, [](Soc& s) {
        const s32 fd = s.Socket(kUdp);
        REQUIRE(fd >= 3);
        CHECK(s.Bind(fd, InetAddr(0, kLoopback)) == 0);
        std::vector<u8> name;
        CHECK(s.AddressOf(0x17, fd, &name) == 0);
        const u16 port = PortOf(name);
        CHECK(port != 0);
        CHECK(name == InetAddr(port, kLoopback));  // the 3DS's layout: length, family, port, address
        CHECK(s.AddressOf(0x18, fd, &name) == kENOTCONN);

        // nothing to read: a non-blocking receive, "don't wait", and a poll that runs into its timeout
        std::vector<u8> data, from;
        CHECK(s.Recv(fd, &data, &from, 4) == kEAGAIN);
        CHECK(s.Fcntl(fd, 4, 4) == 0);
        CHECK(s.Fcntl(fd, 3, 0) == 4);
        CHECK(s.Recv(fd, &data, &from) == kEAGAIN);
        CHECK(s.Fcntl(fd, 4, 0) == 0);
        const auto before = std::chrono::steady_clock::now();
        CHECK(s.Poll(fd, kPollIn, 30) == std::pair<s32, u32>{0, 0});
        CHECK(std::chrono::steady_clock::now() - before >= std::chrono::milliseconds(25));

        CHECK(s.Send(fd, Bytes("hunter"), InetAddr(port, kLoopback)) == 6);
        CHECK(s.Poll(fd, kPollIn | kPollOut, -1) == std::pair<s32, u32>{1, kPollIn | kPollOut});
        CHECK(s.Recv(fd, &data, &from, 2) == 6);  // MSG_PEEK
        CHECK(s.Recv(fd, &data, &from) == 6);
        CHECK(data == Bytes("hunter"));
        CHECK(from == InetAddr(port, kLoopback));

        // the forms with mapped buffers
        CHECK(s.SendMapped(fd, Bytes("a longer one"), InetAddr(port, kLoopback)) == 12);
        CHECK(s.RecvMapped(fd, &data, &from) == 12);
        CHECK(data == Bytes("a longer one"));
        CHECK(from == InetAddr(port, kLoopback));

        // a second socket on the port; the port is free once the first is closed
        const s32 other = s.Socket(kUdp);
        CHECK(s.Bind(other, InetAddr(port, kLoopback)) == -3);
        CHECK(s.Close(fd) == 0);
        CHECK(s.Bind(other, InetAddr(port, kLoopback)) == 0);
    });
}

TEST_CASE("soc:U --internet: the internet session is active while the game has a socket open") {
    CHECK_FALSE(InternetSessionActive());
    Run({"--internet"}, [](Soc& s) {
        CHECK_FALSE(InternetSessionActive());
        const s32 fd = s.Socket(kUdp);
        CHECK(InternetSessionActive());
        CHECK(s.Close(fd) == 0);
        CHECK_FALSE(InternetSessionActive());
        s.Socket(kUdp);  // (left open: the end of the run closes it)
    });
    CHECK_FALSE(InternetSessionActive());
    Run({}, [](Soc& s) {
        s.Socket(kUdp);
        CHECK_FALSE(InternetSessionActive());
    });
}

TEST_CASE("soc:U --internet: SendToMultiple sends to every address from the socket's one port, seen by every session") {
    Run({"--internet"}, [](Soc& s) {
        Soc second(s.rt);  // another session of the same process, without an InitializeSockets of its own
        const s32 sender = s.Socket(kUdp), a = second.Socket(kUdp), b = s.Socket(kUdp);
        REQUIRE(s.Bind(sender, InetAddr(0, kAny)) == 0);
        REQUIRE(s.Bind(a, InetAddr(0, kLoopback)) == 0);
        REQUIRE(second.Bind(b, InetAddr(0, kLoopback)) == 0);
        const u16 sender_port = second.Port(sender);
        CHECK(sender_port != 0);
        std::vector<u8> to = InetAddr(s.Port(a), kLoopback);
        const std::vector<u8> to_b = InetAddr(s.Port(b), kLoopback);
        to.insert(to.end(), to_b.begin(), to_b.end());
        CHECK(s.SendMultiple(sender, Bytes("hall"), to) == 4);
        std::vector<u8> data, from;
        for (const s32 fd : {a, b}) {
            CHECK(second.Recv(fd, &data, &from) == 4);
            CHECK(data == Bytes("hall"));
            CHECK(from == InetAddr(sender_port, kLoopback));
        }
        CHECK(s.SendMultiple(sender, Bytes("hall"), to, 1) == -28);  // EINVAL: no address is that short
        // a bad address stops it with its error, after the good one
        to[9] = 9;  // the second address's family
        CHECK(s.SendMultiple(sender, Bytes("hall"), to) == -5);
        CHECK(s.Recv(a, &data, &from) == 4);
        CHECK(s.Recv(b, &data, &from, 4) == kEAGAIN);
    });
}

TEST_CASE("soc:U --internet: a blocking receive and an endless poll wait for the datagram, and the game goes on") {
    Run({"--internet"}, [](Soc& s) {
        const s32 fd = s.Socket(kUdp);
        REQUIRE(s.Bind(fd, InetAddr(0, kLoopback)) == 0);
        const auto address = InetAddr(s.Port(fd), kLoopback);
        host::Endpoint to;
        std::memcpy(&to.raw_port, &address[2], 2);
        std::memcpy(&to.raw_addr, &address[4], 4);
        const auto send_later = [to] {
            return std::thread([to] {
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                s32 error = 0;
                const std::vector<u8> ping = {1, 2, 3};
                if (const auto socket = host::Socket::Open(2, &error)) socket->Send(ping, 0, &to);
            });
        };
        // the scheduler still runs its timers while the receive waits
        Kernel& kernel = s.rt.GetKernel();
        bool ticked = false;
        kernel.ScheduleAt(kernel.NowTicks() + 268111 * 10, [&ticked] { ticked = true; });
        std::vector<u8> data, from;
        std::thread sender = send_later();
        CHECK(s.Recv(fd, &data, &from) == 3);
        sender.join();
        CHECK(ticked);
        CHECK(data == std::vector<u8>{1, 2, 3});
        sender = send_later();
        CHECK(s.Poll(fd, kPollIn, -1) == std::pair<s32, u32>{1, kPollIn});
        sender.join();
        CHECK(s.Recv(fd, &data, &from) == 3);
        // a socket shut down for reading gives its end, it does not wait
        s.Shutdown(fd, 0);
        CHECK(s.Recv(fd, &data, &from) == 0);
    });
}

TEST_CASE("soc:U --internet: a stream connects, is accepted, carries data both ways and ends") {
    Run({"--internet"}, [](Soc& s) {
        const s32 listener = s.Socket(kTcp), client = s.Socket(kTcp);
        REQUIRE(s.Bind(listener, InetAddr(0, kLoopback)) == 0);
        const auto address = InetAddr(s.Port(listener), kLoopback);
        CHECK(s.Listen(listener) == 0);
        CHECK(s.Connect(client, address) == 0);
        std::vector<u8> peer, name;
        const s32 server = s.AddressOf(4, listener, &peer);
        REQUIRE(server > client);
        CHECK(peer == InetAddr(s.Port(client), kLoopback));
        CHECK(s.AddressOf(0x18, client, &name) == 0);
        CHECK(name == address);
        CHECK(s.Send(client, Bytes("ping")) == 4);
        std::vector<u8> data, from;
        CHECK(s.Recv(server, &data, &from) == 4);
        CHECK(data == Bytes("ping"));
        CHECK(s.Send(server, Bytes("pong!")) == 5);
        CHECK(s.Recv(client, &data, &from) == 5);
        CHECK(s.Shutdown(client, 1) == 0);
        CHECK(s.Recv(server, &data, &from) == 0);
        CHECK(s.Close(listener) == 0);
        // nothing listens there now: a blocking connect waits for the refusal
        CHECK(s.Connect(s.Socket(kTcp), address) == kECONNREFUSED);
    });
}

TEST_CASE("soc:U --internet: options, names and the local address") {
    Run({"--internet", "--internet-domain", "hub.invalid=localhost"}, [](Soc& s) {
        const s32 fd = s.Socket(kUdp);
        CHECK(s.GetOpt(fd, 0xFFFF, 0x1008) == std::pair<s32, s32>{0, 2});  // SO_TYPE
        CHECK(s.SetOpt(fd, 0xFFFF, 4, 1) == 0);                            // SO_REUSEADDR
        CHECK(s.GetOpt(fd, 0xFFFF, 4).second != 0);
        CHECK(s.SetOpt(fd, 0, 8, 33) == 0);  // IP_TTL
        CHECK(s.GetOpt(fd, 0, 8) == std::pair<s32, s32>{0, 33});
        CHECK(s.SetOpt(fd, 0xFFFF, 0x0020, 1) == kENOPROTOOPT);  // no such option on the 3DS

        // GetHostId, and the IP information of GetNetworkOpt: the same address (0 on a machine without a route)
        const auto id = s.Call({ipc::MakeHeader(0x16, 0, 0)}, 3);
        CHECK(id[1] == kResultSuccess);
        CHECK(id[2] == host::DefaultInterface().address);
        s.Receive(0, 12, s.out);
        CHECK(s.Ret({ipc::MakeHeader(0x1A, 3, 0), 0xFFFE, 0x4003, 12}) == 0);
        const auto info = s.Read(s.out, 12);
        CHECK(std::memcmp(info.data(), &id[2], 4) == 0);
        MESSAGE("address " << int(info[0]) << "." << int(info[1]) << "." << int(info[2]) << "." << int(info[3])
                           << ", netmask " << int(info[4]) << "." << int(info[5]) << "." << int(info[6]) << "."
                           << int(info[7]));

        const std::vector<u8> loopback(kLoopback.begin(), kLoopback.end());
        CHECK(s.HostByName("localhost") == std::pair{0, loopback});
        CHECK(s.HostByName("hub.invalid") == std::pair{0, loopback});  // looked up as localhost

        // GetAddrInfo, hints: AI_NUMERICHOST, AF_INET, a datagram socket
        s.Write(s.in, {'1', '2', '7', '.', '0', '.', '0', '.', '1', 0, '8', '0', 0});
        std::vector<u8> hints(0x130);
        hints[0] = 4, hints[4] = 2, hints[8] = 2;
        s.Write(s.in2, hints);
        s.Receive(0, 0x260, s.out);
        const auto reply = s.Call({ipc::MakeHeader(0xF, 4, 6), 10, 3, 0x130, 0x260, ipc::StaticBufferDesc(10, 5), s.in,
                                   ipc::StaticBufferDesc(3, 6), s.in + 10, ipc::StaticBufferDesc(0x130, 7), s.in2},
                                  4);
        CHECK(reply[1] == kResultSuccess);
        CHECK(reply[2] == 0);
        CHECK(reply[3] == 1);
        const auto entry = s.Read(s.out, 0x130);
        CHECK(entry[4] == 2);    // AF_INET
        CHECK(entry[8] == 2);    // datagram
        CHECK(entry[12] == 17);  // UDP
        CHECK(entry[16] == 8);
        CHECK(std::vector<u8>(entry.begin() + 276, entry.begin() + 284) == InetAddr(80, kLoopback));

        // GetNameInfo, numeric
        s.Write(s.in, InetAddr(80, kLoopback));
        s.Receive(0, 32, s.out), s.Receive(1, 32, s.out2);
        CHECK(s.Ret({ipc::MakeHeader(0x10, 4, 2), 8, 32, 32, 2 | 8, ipc::StaticBufferDesc(8, 8), s.in}) == 0);
        CHECK(s.Read(s.out, 10) == std::vector<u8>{'1', '2', '7', '.', '0', '.', '0', '.', '1', 0});
        CHECK(s.Read(s.out2, 3) == std::vector<u8>{'8', '0', 0});
    });
}

TEST_CASE("soc:U without --internet reaches nothing, not even the loopback interface") {
    Run({}, [](Soc& s) {
        const s32 fd = s.Socket(kUdp);
        CHECK(s.Bind(fd, InetAddr(0, kLoopback)) == -4);
        CHECK(s.Bind(fd, InetAddr(0, kAny)) == 0);
        CHECK(s.Send(fd, Bytes("x"), InetAddr(s.Port(fd), kLoopback)) == -40);
        CHECK(s.Call({ipc::MakeHeader(0x16, 0, 0)}, 3)[2] == 0);
    });
}

#endif  // recomp.h
