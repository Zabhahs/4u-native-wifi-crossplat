// Whether the game is online through its own Internet mode right now: any host socket of soc:U open (--internet; the
// game keeps the one to its server open for as long as it is online, and without the switch there is none). For the
// app, which must not stop the game's clock then, and the port's code, which must leave the game's own rules alone
// (real consoles play along). Any thread.
#pragma once

#include <atomic>

namespace mh4n {

inline std::atomic<int> internet_sockets{0};  // (services/soc/soc_host.cpp counts them)

inline bool InternetSessionActive() { return internet_sockets.load(std::memory_order_relaxed) > 0; }

}  // namespace mh4n
