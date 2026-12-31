#pragma once

struct sockaddr;

namespace perlin::util {
    // False for this computer, the local network and every range that is not on the internet. Mods may
    // only connect to public addresses: routers, printers and programs that listen on this computer
    // trust whoever can reach them.
    bool PublicAddress(const sockaddr* address);
}
