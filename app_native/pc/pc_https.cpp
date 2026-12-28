// The online login's HTTPS request on the PC (mh4n/https_post.h says what is asked of it): WinHTTP, which checks the
// server's certificate and its name against Windows' own store by itself.
#include "mh4n/https_post.h"
#include "mh4n/registry.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <windows.h>  // (last: its macros)
#include <winhttp.h>

namespace {

constexpr size_t kMaxAnswer = 64 << 10;

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // (addresses and headers: ASCII)

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    explicit operator bool() const { return h != nullptr; }
};

// Why there was no answer (never what was sent)
mh4n::HttpsResponse Failed(const char* step) {
    std::fprintf(stderr, "[Error] App: the online login: %s failed (Windows' error %lu)\n", step, GetLastError());
    return {};
}

mh4n::HttpsResponse Post(const mh4n::HttpsRequest& request) {
    const std::wstring url = Wide(request.url);
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.dwHostNameLength = c.dwUrlPathLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &c)) return Failed("reading the address");
    if (c.nScheme != INTERNET_SCHEME_HTTPS) return {};
    const std::wstring host(c.lpszHostName, c.dwHostNameLength);
    std::wstring path(c.lpszUrlPath);  // (with its query: they follow each other in `url`)
    if (path.empty()) path = L"/";

    // (the older Windows 7 has no AUTOMATIC_PROXY: as pc_update.cpp)
    Handle session{WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) session.h = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return Failed("starting WinHTTP");
    WinHttpSetTimeouts(session.h, 10000, 10000, 10000, 10000);
    Handle connection{WinHttpConnect(session.h, host.c_str(), c.nPort, 0)};
    if (!connection) return Failed("the connection");
    Handle req{WinHttpOpenRequest(connection.h, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                  WINHTTP_FLAG_SECURE)};
    if (!req) return Failed("the request");
    // (the identity goes to the address the player gave and nowhere else)
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off)) return Failed("the request's options");
    std::wstring headers;
    for (const auto& [name, value] : request.headers) headers += Wide(name + ": " + value + "\r\n");
    const DWORD size = static_cast<DWORD>(request.body.size());
    if (!WinHttpSendRequest(req.h, headers.c_str(), static_cast<DWORD>(-1), const_cast<char*>(request.body.data()), size, size, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr))
        return Failed("the connection to the server");

    mh4n::HttpsResponse response;
    DWORD status = 0, n = sizeof status;
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &n,
                             WINHTTP_NO_HEADER_INDEX))
        return Failed("reading the answer");
    const ULONGLONG end = GetTickCount64() + 15000;  // (a server that sends a byte at a time)
    char buffer[4096];
    for (;;) {
        if (!WinHttpReadData(req.h, buffer, sizeof buffer, &n)) return Failed("reading the answer");
        if (n == 0) break;
        response.body.append(buffer, n);
        if (response.body.size() > kMaxAnswer || GetTickCount64() > end) return {};
    }
    response.status = static_cast<int>(status);
    return response;
}

MH4N_REGISTER(mh4n::HttpsPost, "platform", Post);

}  // namespace
