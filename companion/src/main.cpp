/*  Talonflame Companion — Aroma module (.wms)
    The PPC-side half of Inkay/Bnkay for consoles running wafel_inkay under
    ISFShax. wafel_inkay patches IOSU at boot; this module applies the
    patches that live in the Wii U's own software (DNS, eShop, Miiverse,
    account settings, game matchmaking/peer-to-peer).

    The patch sources in src/patches are from Bnkay (Brewtendo Network
    contributors), itself a fork of Inkay (Pretendo Network contributors).
    TVii is intentionally not included; a separate app handles it.

    Copyright 2022 Pretendo Network contributors <pretendo.network>
    Copyright 2026 Brewtendo Network contributors
    Copyright 2026 Talonflame contributors

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "config.h"
#include "Notification.h"
#include "lang.h"
#include "sysconfig.h"
#include "patches/account_settings.h"
#include "patches/dns_hooks.h"
#include "patches/eshop_applet.h"
#include "patches/game_matchmaking.h"
#include "patches/game_peertopeer.h"
#include "patches/olv_applet.h"
#include "patches/olv_urls.h"
#include "utils/logger.h"
#include "utils/proxy_ca.h"

#include <wums.h>

#include <function_patcher/function_patching.h>
#include <mocha/mocha.h>
#include <notifications/notifications.h>

#include <cstdint>
#include <cstring>
#include <string>

#define COMPANION_VERSION "v1.0.0"

WUMS_MODULE_EXPORT_NAME("talonflame_companion");
WUMS_MODULE_DESCRIPTION("Talonflame PPC-side network patches (pairs with wafel_inkay)");
WUMS_MODULE_VERSION(COMPANION_VERSION);
WUMS_MODULE_AUTHOR("Talonflame, Brewtendo & Pretendo contributors");
WUMS_MODULE_LICENSE("GPLv3");

WUMS_DEPENDS_ON(homebrew_functionpatcher);
WUMS_DEPENDS_ON(homebrew_kernel);
WUMS_DEPENDS_ON(homebrew_notifications);

WUMS_USE_WUT_DEVOPTAB();

namespace {

enum class Network { Nintendo, Brewtendo, Pretendo };

Network gNetwork = Network::Nintendo;
bool gPatchesInstalled = false;
bool gNotified = false;

// wafel_inkay rewrites the IOS-NIM-BOSS "n.app" hostname at this IOSU
// address at boot (see wafel_inkay/source/url_patches.h). Reading it back
// tells us which network this boot is actually patched for, so the two
// halves can never disagree, even if the switcher changed the setting
// after boot (that change only applies on the next boot).
constexpr uint32_t NAPP_HOST_ADDR = 0xE229DE0C;

bool readIosuString(uint32_t addr, char *out, size_t size) {
    size_t words = size / 4;
    for (size_t i = 0; i < words; i++) {
        uint32_t w = 0;
        if (Mocha_IOSUKernelRead32(addr + i * 4, &w) != MOCHA_RESULT_SUCCESS) {
            return false;
        }
        memcpy(out + i * 4, &w, 4);
    }
    out[size - 1] = '\0';
    return true;
}

// The account server URL. IOSU keeps this format string in .bss, which is
// filled in at startup, so wafel_inkay cannot patch it at boot (its pattern
// search of .rodata did not catch it: account requests still went to
// account.nintendo.net). Inkay and Bnkay write it at runtime;
// so does the companion. Keep in step with ACCOUNT_URL_* in
// wafel_inkay/source/url_patches.h.
constexpr uint32_t ACCOUNT_URL_ADDR = 0xE31930D4;
constexpr const char *ACCOUNT_URL_BREWTENDO = "https://%s%saccount.brewtendo.org/v%u/api/";
constexpr const char *ACCOUNT_URL_PRETENDO = "https://%s%saccount.pretendo.cc/v%u/api/";

// Inkay's write_string: whole words, then a read-modify-write for the tail.
void writeIosuString(uint32_t addr, const char *str) {
    size_t len = strlen(str) + 1;
    size_t whole = len - len % 4;
    for (size_t i = 0; i < whole; i += 4) {
        uint32_t w;
        memcpy(&w, str + i, 4);
        Mocha_IOSUKernelWrite32(addr + i, w);
    }
    if (len % 4) {
        uint32_t w = 0;
        Mocha_IOSUKernelRead32(addr + whole, &w);
        memcpy(&w, str + whole, len % 4);
        Mocha_IOSUKernelWrite32(addr + whole, w);
    }
}

bool gReadFailed = false;

Network detectNetwork() {
    char host[32] = {};
    if (!readIosuString(NAPP_HOST_ADDR, host, sizeof(host))) {
        gReadFailed = true;
        return Network::Nintendo;
    }
    if (strcmp(host, "n.app.brewtendo.org") == 0) {
        return Network::Brewtendo;
    }
    if (strcmp(host, "n.app.pretendo.cc") == 0) {
        return Network::Pretendo;
    }
    return Network::Nintendo;
}

const char *networkMessage(Network net) {
    auto strings = get_config_strings(get_system_language());
    switch (net) {
    case Network::Brewtendo: return strings.using_brewtendo_network.data();
    case Network::Pretendo:  return strings.using_pretendo_network.data();
    default:                 return strings.using_nintendo_network.data();
    }
}

// Everything that touches Mocha or FunctionPatcher runs at the first
// application start instead of in WUMS_INITIALIZE. WUMS_INITIALIZE runs
// while the Aroma environment is still being set up, where IOSU access can
// fail; Bnkay does the same work from its plugin, i.e. at application start.
bool gMochaReady = false;
bool gInitDone = false;
bool gFailureShown = false;

void notifyFailure(const char *why) {
    DEBUG_FUNCTION_LINE("%s", why);
    if (!gFailureShown) {
        std::string msg = std::string("Talonflame Companion: ") + why;
        ShowNotification(msg.c_str());
        gFailureShown = true;
    }
}

void initializeOnce() {
    if (gInitDone) {
        return;
    }
    if (!gMochaReady) {
        if (const auto res = Mocha_InitLibrary(); res != MOCHA_RESULT_SUCCESS) {
            // Retried at the next application start.
            notifyFailure("Mocha unavailable, network patches not applied");
            return;
        }
        gMochaReady = true;
    }

    gInitDone = true;
    gNetwork = detectNetwork();
    if (gReadFailed) {
        notifyFailure("could not read IOSU memory, using Nintendo Network");
    }

    // Bnkay's patch code reads these two flags at runtime.
    Config::connect_to_network = gNetwork != Network::Nintendo;
    Config::connect_to_brewtendo = gNetwork == Network::Brewtendo;
    Config::enable_tvii = false;
    Config::initialized = true;
    Config::plugin_is_loaded = true;

    if (!Config::connect_to_network) {
        // Proxy builds still add the mitmproxy CA to the browsers, so Nintendo
        // Network traffic can be inspected. No address is changed.
        if (proxyCaOnly()) {
            if (FunctionPatcher_InitLibrary() != FUNCTION_PATCHER_RESULT_SUCCESS) {
                notifyFailure("FunctionPatcher unavailable, mitmproxy CA not added");
                return;
            }
            patchEshop();
            patchOlvApplet();
            patchAccountSettings();
            gPatchesInstalled = true;
        }
        return;
    }

    writeIosuString(ACCOUNT_URL_ADDR, gNetwork == Network::Brewtendo ? ACCOUNT_URL_BREWTENDO
                                                                     : ACCOUNT_URL_PRETENDO);

    if (FunctionPatcher_InitLibrary() != FUNCTION_PATCHER_RESULT_SUCCESS) {
        notifyFailure("FunctionPatcher unavailable, network patches not applied");
        return;
    }
    patchDNS();
    patchEshop();
    patchOlvApplet();
    patchAccountSettings();
    install_matchmaking_patches();
    gPatchesInstalled = true;
}

} // namespace

WUMS_INITIALIZE() {
    WHBLogCafeInit();
    WHBLogUdpInit();

    if (NotificationModule_InitLibrary() != NOTIFICATION_MODULE_RESULT_SUCCESS) {
        DEBUG_FUNCTION_LINE("NotificationModule_InitLibrary failed");
    }
}

WUMS_DEINITIALIZE() {
    if (gPatchesInstalled) {
        unpatchDNS();
        unpatchEshop();
        unpatchOlvApplet();
        unpatchAccountSettings();
        remove_matchmaking_patches();
        FunctionPatcher_DeInitLibrary();
        gPatchesInstalled = false;
    }
    NotificationModule_DeInitLibrary();
    if (gMochaReady) {
        Mocha_DeInitLibrary();
        gMochaReady = false;
    }

    WHBLogCafeDeinit();
    WHBLogUdpDeinit();
}

WUMS_APPLICATION_STARTS() {
    initializeOnce();
}

WUMS_ALL_APPLICATION_STARTS_DONE() {
    // Per-title patches; each checks Config::connect_to_network itself.
    setup_olv_libs();
    peertopeer_patch();
    matchmaking_notify_titleswitch();
    hotpatchAccountSettings();

    if (gInitDone && !gNotified) {
        ShowNotification(networkMessage(gNetwork));
        gNotified = true;
    }
}
