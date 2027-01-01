/*  Talonflame Companion — mitmproxy support on Nintendo Network
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later

    Builds made with MITMPROXY_CA=1 have the mitmproxy CA as the first
    certificate in ca_pem. On Brewtendo and Pretendo the whole ca_pem replaces
    a browser's rootca.pem. On Nintendo Network nothing else is patched, so
    only the proxy's certificate is added and Nintendo's list stays in use.
*/
#pragma once

#include "config.h"
#include "mitmproxy_ca.h" // generated at buildtime, defines TLNF_MITMPROXY_CA

#include <cstddef>
#include <cstdint>
#include <cstring>

inline bool proxyCaOnly() {
    return TLNF_MITMPROXY_CA && !Config::connect_to_network;
}

// Writes the first certificate of `ca` over the start of the PEM list in
// `buffer`. The file's size can't change, so this costs the certificate(s) it
// lands on; PEM readers skip the leftover partial one. Returns false, leaving
// the buffer alone, if it does not fit.
inline bool overlayFirstCert(uint8_t *buffer, size_t size, const char *ca) {
    constexpr char end[] = "-----END CERTIFICATE-----\n";
    const char *stop = strstr(ca, end);
    if (!stop) {
        return false;
    }
    size_t len = (size_t) (stop - ca) + sizeof(end) - 1;
    if (len > size) {
        return false;
    }
    memcpy(buffer, ca, len);
    return true;
}
