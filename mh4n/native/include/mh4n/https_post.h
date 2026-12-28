// The one HTTPS request the online services make: frd:u's login (services/frd/nasc.h). The runtime has no TLS of its
// own, so the platform gives it one, registered from its own code like the other host devices (host.h):
//
//     MH4N_REGISTER(HttpsPost, "platform", [](const HttpsRequest& request) { ... return HttpsResponse{200, body}; });
//
// Without one, every online login fails at once (HTTP status 0). The function runs on a host thread of its own and
// may block, but must end by itself (a time-out) and not throw. The request carries the player's console identity:
// the function must check the server's certificate against the host's trust store, must not follow redirects (the
// answer is then the redirect's own status) and must log neither body.
// shortcut: no way to ask for a client certificate (the console sends one, ctr-common-1), add one if a server refuses
// the connection without it.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace mh4n {

struct HttpsRequest {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

struct HttpsResponse {
    int status = 0;  // the HTTP status; 0 when there was no answer (no network, TLS refused, a time-out)
    std::string body;
};

using HttpsPost = std::function<HttpsResponse(const HttpsRequest&)>;

}  // namespace mh4n
