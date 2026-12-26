/*  Talonflame Switcher — reads back what wafel_inkay patched at this boot
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "bootstatus.h"
#include "tlnf_config.h"

#include <mocha/mocha.h>

#include <cstring>

namespace {

constexpr uint32_t NAPP_HOST_ADDR = 0xE229DE0C;

bool readIosuString(uint32_t addr, char *out, size_t size) {
    for (size_t i = 0; i < size / 4; i++) {
        uint32_t w = 0;
        if (Mocha_IOSUKernelRead32(addr + i * 4, &w) != MOCHA_RESULT_SUCCESS) {
            return false;
        }
        memcpy(out + i * 4, &w, 4);
    }
    out[size - 1] = '\0';
    return true;
}

} // namespace

BootStatus readBootStatus() {
    BootStatus st;

    char host[32] = {};
    if (!readIosuString(NAPP_HOST_ADDR, host, sizeof(host))) {
        return st;
    }
    st.host = host;
    if (st.host == "n.app.brewtendo.org") {
        st.network = TLNF_PROFILE_BREWTENDO;
    } else if (st.host == "n.app.pretendo.cc") {
        st.network = TLNF_PROFILE_PRETENDO;
    } else {
        st.network = TLNF_PROFILE_NINTENDO;
    }

    st.readable = true;
    return st;
}
