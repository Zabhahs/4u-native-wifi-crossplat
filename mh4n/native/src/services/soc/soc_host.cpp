// Derived from Azahar src/core/hle/service/soc/soc_u.cpp and src/core/hle/service/soc/soc_u.h at
// 5f3306d13cab40bbd5cf38f2cf3ae8b6e6eedca6 (GPL-2.0-or-later: each of them says "GPLv2 or any later
// version"): the translations between the 3DS's numbers and the host's of errors (error_map,
// gai_error_map), protocols, options, flags and poll events, the option values, and the lookup of the
// default interface (GetDefaultInterfaceInfo).
// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project (soc_u.cpp)
// Copyright 2014-2025 Citra Emulator Project / Azahar Emulator Project (soc_u.h)
//
// Departures from Azahar: an error without a 3DS number is EIO (or EAI_NONAME), where Azahar returns the
// host's own, which a guest could read as a success; an unknown option is ENOPROTOOPT, where Azahar
// passes its number on to the host; SO_ERROR gives the 3DS's number; the default interface is found with
// a datagram socket, which sends nothing, and is looked up each time (a phone changes networks); a
// datagram larger than the buffer is cut on Windows too, as on the other hosts; IPv4 only, as the
// service's sockets are.
#include "soc_host.h"

#include <cerrno>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "../../net/net_internal.h"
#include "mh4n/internet_session.h"

namespace mh4n::soc::host {

namespace {

#ifdef _WIN32
#define MH4N_NETERR(name) WSA##name
using NativeSocket = SOCKET;
int LastError() {
    return WSAGetLastError();
}
void CloseNative(NativeSocket fd) {
    closesocket(fd);
}
#else
#define MH4N_NETERR(name) name
using NativeSocket = int;
int LastError() {
    return errno;
}
void CloseNative(NativeSocket fd) {
    close(fd);
}
#endif

NativeSocket Native(std::intptr_t fd) {
    return static_cast<NativeSocket>(fd);
}

constexpr s32 kEagain = -6, kEinprogress = -26, kEinval = -28, kEio = -29, kEnoProtoOpt = -51;
constexpr s32 kEaiFamily = -303, kEaiNoName = -305;

// The result of a call that returns 0 or more, or -1 and an error.
template <class T> s32 ResultOf(T ret) {
    return ret < 0 ? TranslateError(LastError()) : static_cast<s32>(ret);
}

sockaddr_in ToSockaddr(const Endpoint& address) {
    sockaddr_in out{};
    out.sin_family = AF_INET;
    out.sin_port = address.raw_port;
    out.sin_addr.s_addr = address.raw_addr;
    return out;
}

Endpoint FromSockaddr(const sockaddr_in& address) {
    return {address.sin_port, address.sin_addr.s_addr};
}

int MessageFlags(u32 flags) {
    int out = 0;
    if (flags & 1) out |= MSG_OOB;
    if (flags & 2) out |= MSG_PEEK;
    return out;
}

// Azahar's sockopt_map, without the options it maps to nothing.
struct Option {
    int level;
    int name;
};
std::optional<Option> TranslateOption(u32 level, s32 opt) {
    switch (level) {
    case 0x0000:  // SOL_IP
        switch (opt) {
        case 0x0007: return Option{IPPROTO_IP, IP_TOS};
        case 0x0008: return Option{IPPROTO_IP, IP_TTL};
        case 0x0009: return Option{IPPROTO_IP, IP_MULTICAST_LOOP};
        case 0x000A: return Option{IPPROTO_IP, IP_MULTICAST_TTL};
        case 0x000B: return Option{IPPROTO_IP, IP_ADD_MEMBERSHIP};
        case 0x000C: return Option{IPPROTO_IP, IP_DROP_MEMBERSHIP};
        default: return std::nullopt;
        }
    case 0x0006:  // SOL_TCP
        if (opt == 0x2001) return Option{IPPROTO_TCP, TCP_NODELAY};
        return std::nullopt;
    case 0xFFFF:  // SOL_SOCKET
        switch (opt) {
        case 0x0004: return Option{SOL_SOCKET, SO_REUSEADDR};
        case 0x0080: return Option{SOL_SOCKET, SO_LINGER};
        case 0x0100: return Option{SOL_SOCKET, SO_OOBINLINE};
        case 0x1001: return Option{SOL_SOCKET, SO_SNDBUF};
        case 0x1002: return Option{SOL_SOCKET, SO_RCVBUF};
        case 0x1003: return Option{SOL_SOCKET, SO_SNDLOWAT};
        case 0x1004: return Option{SOL_SOCKET, SO_RCVLOWAT};
        case 0x1008: return Option{SOL_SOCKET, SO_TYPE};
        case 0x1009: return Option{SOL_SOCKET, SO_ERROR};
        default: return std::nullopt;
        }
    default:
        return std::nullopt;
    }
}

struct PollBit {
    u32 linux_bit;
    int host_bit;
};
constexpr PollBit kPollBits[] = {
    {0x002, POLLPRI},    {0x040, POLLRDNORM}, {0x080, POLLRDBAND}, {0x100, POLLWRNORM},
    {0x200, POLLWRBAND}, {0x008, POLLERR},    {0x010, POLLHUP},    {0x020, POLLNVAL},
};

}  // namespace

s32 TranslateError(int error) {
    struct Entry {
        int host;
        s32 ctr;
    };
    static constexpr Entry kMap[] = {
        {MH4N_NETERR(EACCES), 2},
        {MH4N_NETERR(EADDRINUSE), 3},
        {MH4N_NETERR(EADDRNOTAVAIL), 4},
        {MH4N_NETERR(EAFNOSUPPORT), 5},
        {MH4N_NETERR(EWOULDBLOCK), 6},
        {MH4N_NETERR(EALREADY), 7},
        {MH4N_NETERR(EBADF), 8},
        {MH4N_NETERR(ECONNABORTED), 13},
        {MH4N_NETERR(ECONNREFUSED), 14},
        {MH4N_NETERR(ECONNRESET), 15},
        {MH4N_NETERR(EDESTADDRREQ), 17},
        {MH4N_NETERR(EFAULT), 21},
        {MH4N_NETERR(EHOSTUNREACH), 23},
        {MH4N_NETERR(EINPROGRESS), 26},
        {MH4N_NETERR(EINTR), 27},
        {MH4N_NETERR(EINVAL), 28},
        {MH4N_NETERR(EISCONN), 30},
        {MH4N_NETERR(EMFILE), 33},
        {MH4N_NETERR(EMSGSIZE), 35},
        {MH4N_NETERR(ENETDOWN), 38},
        {MH4N_NETERR(ENETRESET), 39},
        {MH4N_NETERR(ENETUNREACH), 40},
        {MH4N_NETERR(ENOBUFS), 42},
        {MH4N_NETERR(ENOPROTOOPT), 51},
        {MH4N_NETERR(ENOTCONN), 56},
        {MH4N_NETERR(EOPNOTSUPP), 63},
        {MH4N_NETERR(EPROTONOSUPPORT), 68},
        {MH4N_NETERR(EPROTOTYPE), 69},
        {MH4N_NETERR(ETIMEDOUT), 76},
#ifdef _WIN32
        {WSAESHUTDOWN, 56},
        {WSAENOTSOCK, 8},
#else
        {ENOTSOCK, 59},
        {ENFILE, 41},
        {ENODEV, 44},
        {ENOMEM, 49},
        {EPERM, 65},
        {EPIPE, 66},
        {EPROTO, 67},
#endif
    };
    for (const Entry& entry : kMap) {
        if (entry.host == error) return -entry.ctr;
    }
    return kEio;
}

s32 TranslateGaiError(int error) {
#ifndef _WIN32
    if (error == EAI_SYSTEM) return TranslateError(errno);
#endif
    switch (error) {
    case EAI_AGAIN: return -302;
    case EAI_FAMILY: return kEaiFamily;
    case EAI_MEMORY: return -304;
    case EAI_SOCKTYPE: return -307;
    default: return kEaiNoName;
    }
}

int PollToHost(u32 linux_events) {
    int out = 0;
    for (const PollBit& bit : kPollBits) {
        if (linux_events & bit.linux_bit) out |= bit.host_bit;
    }
#ifdef _WIN32
    out &= POLLRDNORM | POLLWRNORM;  // WSAPoll refuses a request with any other bit but POLLRDBAND
#endif
    return out;
}

u32 PollFromHost(int host_events) {
    u32 out = 0;
    for (const PollBit& bit : kPollBits) {
        if (host_events & bit.host_bit) out |= bit.linux_bit;
    }
    return out;
}

bool Start() {
    return rooms::detail::EnsureEnet();
}

// ---- sockets -----------------------------------------------------------------------------------------------

std::shared_ptr<Socket> Socket::Adopt(std::intptr_t fd, s32* error) {
    if (fd == -1) {
        *error = TranslateError(LastError());
        return nullptr;
    }
    std::shared_ptr<Socket> socket(new Socket(fd));
#ifdef _WIN32
    u_long on = 1;
    const bool ok = ioctlsocket(Native(fd), FIONBIO, &on) == 0;
    // Without this, a datagram sent to a closed port makes the next receive fail (WSAECONNRESET).
    BOOL report_reset = FALSE;
    DWORD returned = 0;
    WSAIoctl(Native(fd), _WSAIOW(IOC_VENDOR, 12), &report_reset, sizeof report_reset, nullptr, 0, &returned, nullptr,
             nullptr);
#else
    const bool ok = fcntl(Native(fd), F_SETFL, fcntl(Native(fd), F_GETFL, 0) | O_NONBLOCK) == 0;
#endif
    if (!ok) {
        *error = TranslateError(LastError());
        return nullptr;
    }
    return socket;
}

std::shared_ptr<Socket> Socket::Open(u32 type, s32* error) {
    return Adopt(static_cast<std::intptr_t>(::socket(AF_INET, type == 1 ? SOCK_STREAM : SOCK_DGRAM, 0)), error);
}

Socket::Socket(std::intptr_t fd) : fd_(fd) {
    ++internet_sockets;
}

Socket::~Socket() {
    CloseNative(Native(fd_));
    --internet_sockets;
}

s32 Socket::Bind(const Endpoint& address) {
    const sockaddr_in sa = ToSockaddr(address);
    return ResultOf(::bind(Native(fd_), reinterpret_cast<const sockaddr*>(&sa), sizeof sa));
}

s32 Socket::Listen(u32 backlog) {
    return ResultOf(::listen(Native(fd_), static_cast<int>(backlog)));
}

std::shared_ptr<Socket> Socket::Accept(Endpoint* peer, s32* error) {
    sockaddr_in sa{};
    socklen_t size = sizeof sa;
    const auto fd = static_cast<std::intptr_t>(::accept(Native(fd_), reinterpret_cast<sockaddr*>(&sa), &size));
    *peer = FromSockaddr(sa);
    return Adopt(fd, error);
}

s32 Socket::Connect(const Endpoint& address) {
    const sockaddr_in sa = ToSockaddr(address);
    const s32 ret = ResultOf(::connect(Native(fd_), reinterpret_cast<const sockaddr*>(&sa), sizeof sa));
    return ret == kEagain ? kEinprogress : ret;  // Winsock's name for it
}

std::optional<s32> Socket::ConnectResult() {
    const bool ready = Poll(0x100) != 0;
    // Asked even when poll says nothing: before Windows 10 2004, WSAPoll never tells a failed connection.
    int error = 0;
    socklen_t size = sizeof error;
    if (::getsockopt(Native(fd_), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0) {
        return TranslateError(LastError());
    }
    if (error != 0) return TranslateError(error);
    if (ready) return 0;
    return std::nullopt;
}

s32 Socket::Send(std::span<const u8> data, u32 flags, const Endpoint* to) {
    int host_flags = MessageFlags(flags);
#ifdef MSG_NOSIGNAL
    host_flags |= MSG_NOSIGNAL;
#endif
    sockaddr_in sa{};
    if (to != nullptr) sa = ToSockaddr(*to);
    return ResultOf(::sendto(Native(fd_), reinterpret_cast<const char*>(data.data()),
#ifdef _WIN32
                             static_cast<int>(data.size()),
#else
                             data.size(),
#endif
                             host_flags, to != nullptr ? reinterpret_cast<const sockaddr*>(&sa) : nullptr,
                             to != nullptr ? static_cast<socklen_t>(sizeof sa) : 0));
}

s32 Socket::Receive(std::span<u8> data, u32 flags, std::optional<Endpoint>* from) {
    sockaddr_in sa{};
    socklen_t size = sizeof sa;
    const auto ret = ::recvfrom(Native(fd_), reinterpret_cast<char*>(data.data()),
#ifdef _WIN32
                                static_cast<int>(data.size()),
#else
                                data.size(),
#endif
                                MessageFlags(flags), reinterpret_cast<sockaddr*>(&sa), &size);
    s32 result = ResultOf(ret);
#ifdef _WIN32
    if (ret < 0 && WSAGetLastError() == WSAEMSGSIZE) result = static_cast<s32>(data.size());
#endif
    // (a connected stream gives no address)
    if (result >= 0 && from != nullptr && sa.sin_family == AF_INET) *from = FromSockaddr(sa);
    return result;
}

s32 Socket::Shutdown(s32 how) {
    if (how < 0 || how > 2) return kEinval;
    return ResultOf(::shutdown(Native(fd_), how));  // 0, 1 and 2 are the same everywhere
}

s32 Socket::Name(bool peer, Endpoint* address) {
    sockaddr_in sa{};
    socklen_t size = sizeof sa;
    const s32 ret = ResultOf((peer ? ::getpeername : ::getsockname)(Native(fd_), reinterpret_cast<sockaddr*>(&sa), &size));
    if (ret == 0) *address = FromSockaddr(sa);
    return ret;
}

s32 Socket::GetOption(u32 level, s32 opt, std::vector<u8>* value) {
    const std::optional<Option> option = TranslateOption(level, opt);
    if (!option) return kEnoProtoOpt;
    if (option->level == SOL_SOCKET && option->name == SO_LINGER) {
        linger data{};
        socklen_t size = sizeof data;
        const s32 ret = ResultOf(::getsockopt(Native(fd_), option->level, option->name, reinterpret_cast<char*>(&data), &size));
        const s32 words[2] = {data.l_onoff, data.l_linger};
        value->resize(sizeof words);
        std::memcpy(value->data(), words, sizeof words);
        return ret;
    }
    int data = 0;
    socklen_t size = sizeof data;
    const s32 ret = ResultOf(::getsockopt(Native(fd_), option->level, option->name, reinterpret_cast<char*>(&data), &size));
    if (option->level == SOL_SOCKET && option->name == SO_ERROR && data != 0) data = -TranslateError(data);
    value->resize(sizeof data);
    std::memcpy(value->data(), &data, sizeof data);
    return ret;
}

s32 Socket::SetOption(u32 level, s32 opt, std::span<const u8> value) {
    const std::optional<Option> option = TranslateOption(level, opt);
    if (!option) return kEnoProtoOpt;
    const auto set = [&](const void* data, std::size_t size) {
        return ResultOf(::setsockopt(Native(fd_), option->level, option->name, static_cast<const char*>(data),
                                     static_cast<socklen_t>(size)));
    };
    if (option->level == SOL_SOCKET && option->name == SO_LINGER) {
        s32 words[2];
        if (value.size() != sizeof words) return kEinval;
        std::memcpy(words, value.data(), sizeof words);
        linger data{};
        data.l_onoff = static_cast<decltype(data.l_onoff)>(words[0]);
        data.l_linger = static_cast<decltype(data.l_linger)>(words[1]);
        return set(&data, sizeof data);
    }
    // 1, 2 and 4 byte values become an int; anything else (a multicast membership) goes as it is
    if (value.size() != 1 && value.size() != 2 && value.size() != 4) return set(value.data(), value.size());
    int number = 0;
    std::memcpy(&number, value.data(), value.size());
    if (option->level == IPPROTO_IP && option->name == IP_TTL && number == 0) number = 64;  // back to the default
    return set(&number, sizeof number);
}

u32 Socket::Poll(u32 linux_events) {
#ifdef _WIN32
    WSAPOLLFD fd{};
#else
    pollfd fd{};
#endif
    fd.fd = Native(fd_);
    fd.events = static_cast<short>(PollToHost(linux_events));
#ifdef _WIN32
    const int got = WSAPoll(&fd, 1, 0);
#else
    const int got = ::poll(&fd, 1, 0);
#endif
    return got > 0 ? PollFromHost(fd.revents) : 0;
}

// ---- the interface and names ----------------------------------------------------------------------------------

InterfaceInfo DefaultInterface() {
    InterfaceInfo info;
    s32 error = 0;
    const std::shared_ptr<Socket> socket = Socket::Open(2, &error);
    if (!socket) return info;
    // Connecting a datagram socket only picks the route: nothing is sent to 8.8.8.8.
    Endpoint local;
    if (socket->Connect({htons(53), htonl(0x08080808)}) != 0 || socket->Name(false, &local) != 0) return info;
    info.address = local.raw_addr;
#ifdef _WIN32
    const NativeSocket probe = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (probe == INVALID_SOCKET) return info;
    std::vector<INTERFACE_INFO> list(100);
    DWORD used = 0;
    if (WSAIoctl(probe, SIO_GET_INTERFACE_LIST, nullptr, 0, list.data(),
                 static_cast<DWORD>(list.size() * sizeof(INTERFACE_INFO)), &used, nullptr, nullptr) != 0) {
        used = 0;
    }
    closesocket(probe);
    list.resize(used / sizeof(INTERFACE_INFO));
    for (const INTERFACE_INFO& entry : list) {
        if (entry.iiAddress.AddressIn.sin_addr.s_addr == info.address) {
            info.netmask = entry.iiNetmask.AddressIn.sin_addr.s_addr;
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return info;
    for (const ifaddrs* entry = list; entry != nullptr; entry = entry->ifa_next) {
        if (entry->ifa_addr != nullptr && entry->ifa_netmask != nullptr && entry->ifa_addr->sa_family == AF_INET &&
            reinterpret_cast<const sockaddr_in*>(entry->ifa_addr)->sin_addr.s_addr == info.address) {
            info.netmask = reinterpret_cast<const sockaddr_in*>(entry->ifa_netmask)->sin_addr.s_addr;
        }
    }
    freeifaddrs(list);
#endif
    info.broadcast = info.address | ~info.netmask;
    return info;
}

std::string ReplaceDomain(const std::string& name, const std::string& from, const std::string& to) {
    if (from.empty() || !name.ends_with(from)) return name;
    const std::size_t at = name.size() - from.size();
    if (at > 0 && name[at - 1] != '.') return name;  // (another domain that ends in the same letters)
    return name.substr(0, at) + to;
}

s32 GetAddrInfo(const char* node, const char* service, s32 flags, s32 family, s32 socktype, s32 protocol,
                std::vector<AddressEntry>* out) {
    if (family != 0 && family != 2) return kEaiFamily;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    if (flags & 1) hints.ai_flags |= AI_PASSIVE;
    if (flags & 2) hints.ai_flags |= AI_CANONNAME;
    if (flags & 4) hints.ai_flags |= AI_NUMERICHOST;
    if (flags & 8) hints.ai_flags |= AI_NUMERICSERV;
    hints.ai_socktype = socktype == 1 ? SOCK_STREAM : socktype == 2 ? SOCK_DGRAM : socktype;
    hints.ai_protocol = protocol;  // 0, 6 and 17 are the same everywhere
    addrinfo* list = nullptr;
    if (const int error = ::getaddrinfo(node, service, &hints, &list); error != 0) return TranslateGaiError(error);
    for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
        if (entry->ai_family != AF_INET || entry->ai_addr == nullptr) continue;
        AddressEntry& result = out->emplace_back();
        result.flags = flags & 0xF;
        result.socktype = entry->ai_socktype == SOCK_STREAM ? 1 : entry->ai_socktype == SOCK_DGRAM ? 2 : -1;
        result.protocol = entry->ai_protocol;
        result.address = FromSockaddr(*reinterpret_cast<const sockaddr_in*>(entry->ai_addr));
        if (entry->ai_canonname != nullptr) result.canonical_name = entry->ai_canonname;
    }
    freeaddrinfo(list);
    return 0;
}

s32 GetNameInfo(const Endpoint& address, s32 flags, std::string* node, std::string* service) {
    int host_flags = 0;
    if (flags & 1) host_flags |= NI_NOFQDN;
    if (flags & 2) host_flags |= NI_NUMERICHOST;
    if (flags & 4) host_flags |= NI_NAMEREQD;
    if (flags & 8) host_flags |= NI_NUMERICSERV;
    if (flags & 16) host_flags |= NI_DGRAM;
    const sockaddr_in sa = ToSockaddr(address);
    char node_text[1025] = {}, service_text[32] = {};  // NI_MAXHOST, NI_MAXSERV
    const int error = ::getnameinfo(reinterpret_cast<const sockaddr*>(&sa), sizeof sa, node_text, sizeof node_text,
                                    service_text, sizeof service_text, host_flags);
    if (error != 0) return TranslateGaiError(error);
    *node = node_text;
    *service = service_text;
    return 0;
}

}  // namespace mh4n::soc::host
