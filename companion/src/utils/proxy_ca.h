/*  Talonflame Companion — mitmproxy support on Nintendo Network
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later

    Builds made with MITMPROXY_CA=1 have the mitmproxy CA in ca_pem. On
    Nintendo Network, where nothing else is patched, they still replace the
    browsers' rootca.pem with ca_pem, exactly as on Brewtendo and Pretendo.
    Nintendo's own CAs are not in ca_pem, so those apps then only connect
    through the proxy.
*/
#pragma once

#include "config.h"
#include "mitmproxy_ca.h" // generated at buildtime, defines TLNF_MITMPROXY_CA

inline bool proxyCaOnly() {
    return TLNF_MITMPROXY_CA && !Config::connect_to_network;
}
