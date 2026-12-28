// Derived from Azahar src/core/hle/service/soc/soc_u.cpp and src/core/hle/service/soc/soc_u.h at
// 5f3306d13cab40bbd5cf38f2cf3ae8b6e6eedca6 (GPL-2.0-or-later); see soc_host.cpp.
// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project (soc_u.cpp)
// Copyright 2014-2025 Citra Emulator Project / Azahar Emulator Project (soc_u.h)
//
// The host's sockets, in the numbers of soc:U: what the service calls with --internet. Every result is
// 0 or more, or a 3DS error number negated.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "mh4n/types.h"

namespace mh4n::soc::host {

// An IPv4 address and port as the guest and the network write them (network byte order).
struct Endpoint {
    u16 raw_port = 0;
    u32 raw_addr = 0;
};

// An errno (Windows: a Winsock error) and a getaddrinfo error as the 3DS's, negated.
s32 TranslateError(int error);
s32 TranslateGaiError(int error);

// Poll bits: Linux's numbers, which soc_u.cpp's tables use, and the host's.
int PollToHost(u32 linux_events);
u32 PollFromHost(int host_events);

// Starts the host's network library (Winsock). False if it could not.
bool Start();

// A host socket, always non-blocking: the service does the waiting.
class Socket {
public:
    // `type`: 1 stream, 2 datagram. Null, with the error in *error, on failure.
    static std::shared_ptr<Socket> Open(u32 type, s32* error);
    ~Socket();
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    s32 Bind(const Endpoint& address);
    s32 Listen(u32 backlog);
    std::shared_ptr<Socket> Accept(Endpoint* peer, s32* error);
    s32 Connect(const Endpoint& address);  // EINPROGRESS (-26) when it goes on; then ConnectResult
    std::optional<s32> ConnectResult();    // nullopt while it goes on
    // `flags`: the 3DS's (1 out of band, 2 peek). `to`, `from`: null for none.
    s32 Send(std::span<const u8> data, u32 flags, const Endpoint* to);
    s32 Receive(std::span<u8> data, u32 flags, std::optional<Endpoint>* from);
    s32 Shutdown(s32 how);
    s32 Name(bool peer, Endpoint* address);
    // `level` and `opt` are the 3DS's; a value is an int, or l_onoff and l_linger (two s32).
    s32 GetOption(u32 level, s32 opt, std::vector<u8>* value);
    s32 SetOption(u32 level, s32 opt, std::span<const u8> value);
    u32 Poll(u32 linux_events);  // what is ready now

private:
    explicit Socket(std::intptr_t fd) : fd_(fd) {}
    static std::shared_ptr<Socket> Adopt(std::intptr_t fd, s32* error);
    std::intptr_t fd_;
};

// The IPv4 interface that reaches the internet, in network byte order; zeros without one.
struct InterfaceInfo {
    u32 address = 0;
    u32 netmask = 0;
    u32 broadcast = 0;
};
InterfaceInfo DefaultInterface();

// `name` with the domain `from` at its end replaced by `to`; `name` as it is if it is not in that domain or
// `from` is empty.
std::string ReplaceDomain(const std::string& name, const std::string& from, const std::string& to);

// One result of getaddrinfo, in 3DS numbers.
struct AddressEntry {
    s32 flags = 0;
    s32 socktype = 0;
    s32 protocol = 0;
    Endpoint address;
    std::string canonical_name;
};
// Both may block for as long as the host's resolver does. Null `node` or `service`: not given.
s32 GetAddrInfo(const char* node, const char* service, s32 flags, s32 family, s32 socktype, s32 protocol,
                std::vector<AddressEntry>* out);
s32 GetNameInfo(const Endpoint& address, s32 flags, std::string* node, std::string* service);

}  // namespace mh4n::soc::host
