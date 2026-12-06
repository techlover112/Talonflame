/*  Talonflame Switcher — per-user, per-network account.dat slots
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "accounts.h"
#include "fsutil.h"

#include <mocha/mocha.h>
#include <nn/act.h>

#include <cstdio>

#define SD_ROOT  "fs:/vol/external01/wiiu/talonflame"
#define MLC_NAME "storage_mlc"
#define ACT_DIR  MLC_NAME ":/usr/save/system/act"

static const char *const kNames[NETWORK_COUNT] = {"Nintendo Network", "Brewtendo Network", "Pretendo Network"};
static const char *const kKeys[NETWORK_COUNT] = {"nintendo", "brewtendo", "pretendo"};

static bool gMochaReady = false;
static bool gMlcMounted = false;
static bool gActReady = false;

const char *networkName(int net) {
    return (net >= 0 && net < NETWORK_COUNT) ? kNames[net] : "Unknown";
}

const char *networkKey(int net) {
    return (net >= 0 && net < NETWORK_COUNT) ? kKeys[net] : "unknown";
}

static std::string pidHex(uint32_t pid) {
    char buf[9];
    snprintf(buf, sizeof(buf), "%08x", (unsigned int)pid);
    return buf;
}

static std::string liveAccountPath(const User &u) {
    return std::string(ACT_DIR "/") + pidHex(u.persistentId) + "/account.dat";
}

static std::string userDir(const User &u) {
    return std::string(SD_ROOT "/accounts/") + pidHex(u.persistentId);
}

static std::string slotPath(const User &u, int net) {
    return userDir(u) + "/" + networkKey(net) + ".dat";
}

static std::string tagPath(const User &u) {
    return userDir(u) + "/current.txt";
}

std::string accountsInit() {
    if (Mocha_InitLibrary() != MOCHA_RESULT_SUCCESS) {
        return "Mocha is not available (is wafel_mocha / MochaPayload loaded?)";
    }
    gMochaReady = true;
    if (Mocha_MountFS(MLC_NAME, nullptr, "/vol/storage_mlc01") != MOCHA_RESULT_SUCCESS) {
        return "could not mount the system storage (MLC)";
    }
    gMlcMounted = true;
    nn::act::Initialize();
    gActReady = true;
    if (!fsutil::makeDirs(SD_ROOT "/accounts")) {
        return "could not create sd:/wiiu/talonflame";
    }
    return "";
}

void accountsShutdown() {
    if (gActReady) {
        nn::act::Finalize();
    }
    if (gMlcMounted) {
        Mocha_UnmountFS(MLC_NAME);
    }
    if (gMochaReady) {
        Mocha_DeInitLibrary();
    }
    gActReady = gMlcMounted = gMochaReady = false;
}

static std::string miiName(uint8_t slot) {
    int16_t raw[nn::act::MiiNameSize] = {};
    if (nn::act::GetMiiNameEx(raw, slot).IsFailure()) {
        return "?";
    }
    std::string out;
    for (size_t i = 0; i < nn::act::MiiNameSize && raw[i]; i++) {
        uint16_t c = (uint16_t)raw[i];
        out += (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    return out.empty() ? "?" : out;
}

void refreshUser(User &u) {
    for (int n = 0; n < NETWORK_COUNT; n++) {
        u.hasSaved[n] = fsutil::exists(slotPath(u, n));
    }
    u.tag = -1;
    std::string t;
    if (fsutil::readText(tagPath(u), t)) {
        for (int n = 0; n < NETWORK_COUNT; n++) {
            if (t == kKeys[n]) {
                u.tag = n;
            }
        }
    }
}

std::vector<User> enumerateUsers() {
    std::vector<User> users;
    for (uint8_t slot = 1; slot <= 12; slot++) {
        if (!nn::act::IsSlotOccupied(slot)) {
            continue;
        }
        User u;
        u.slot = slot;
        u.persistentId = nn::act::GetPersistentIdEx(slot);
        u.name = miiName(slot);
        u.networkAccount = nn::act::IsNetworkAccountEx(slot);
        refreshUser(u);
        users.push_back(u);
    }
    return users;
}

bool setTag(User &u, int net) {
    if (!fsutil::makeDirs(userDir(u)) || !fsutil::writeText(tagPath(u), networkKey(net))) {
        return false;
    }
    u.tag = net;
    return true;
}

bool saveToSlot(User &u, int net, std::string &err) {
    if (!fsutil::makeDirs(userDir(u))) {
        err = "could not create " + userDir(u);
        return false;
    }
    if (!fsutil::copyFile(liveAccountPath(u), slotPath(u, net))) {
        err = "could not copy account.dat to the SD card";
        return false;
    }
    u.hasSaved[net] = true;
    return true;
}

// Replaces the live account.dat with `data` (written, then read back and
// compared). No copy goes to the SD card; if the write fails, the original
// is put back from memory.
static bool writeLive(User &u, const std::vector<uint8_t> &data, std::string &err) {
    std::vector<uint8_t> original;
    if (!fsutil::readFile(liveAccountPath(u), original) || original.empty()) {
        err = "could not read account.dat, nothing was changed";
        return false;
    }
    if (!fsutil::writeFileVerified(liveAccountPath(u), data)) {
        fsutil::writeFileVerified(liveAccountPath(u), original);
        err = "writing account.dat failed; original put back";
        return false;
    }
    return true;
}

bool restoreSlot(User &u, int net, std::string &err) {
    std::vector<uint8_t> slotData;
    if (!fsutil::readFile(slotPath(u, net), slotData) || slotData.empty()) {
        err = std::string("no saved ") + networkName(net) + " account for this user";
        return false;
    }
    // The only copy kept of the account being swapped out is the one in its
    // own network's slot.
    if (u.tag >= 0 && u.tag != net && !saveToSlot(u, u.tag, err)) {
        return false;
    }
    if (!writeLive(u, slotData, err)) {
        return false;
    }
    setTag(u, net);
    return true;
}

// account.dat is a text file: an "AccountInstance_..." header line, then
// key=value lines. These keys describe the linked online account; every
// other key (Mii, birthday, country, server environment, ...) is kept.
static const char *const kClearedKeys[] = {
    "AccountId", "NfsPassword", "EciVirtualAccount", "MiiImageUrl", "EmailAddress",
    "StickyAccountId", "NextAccountId", "MiiImageLastModifiedDate",
};
static const char *const kZeroedKeys[] = {
    "PrincipalId", "StickyPrincipalId", "SimpleAddressId", "IsPasswordCacheEnabled",
    "IsMailAddressValidated", "NeedsToDownloadMiiImage", "IsServerAccountDeleted",
    "ServerAccountStatus", "LastAuthenticationResult", "IsPersistentIdUploaded",
    "IsConsoleAccountInfoUploaded",
};
// Fixed-width hex blobs: zero-filled at their existing length.
static const char *const kZeroFilledKeys[] = {"AccountPasswordCache", "AccountPasswordHash"};

template <size_t N>
static bool keyIn(const std::string &key, const char *const (&list)[N]) {
    for (const char *k : list) {
        if (key == k) {
            return true;
        }
    }
    return false;
}

bool unlinkLive(User &u, std::string &err) {
    if (!u.networkAccount) {
        err = "this user has no linked account";
        return false;
    }
    if (u.tag < 0) {
        err = "mark which network the live account is for first";
        return false;
    }

    std::vector<uint8_t> raw;
    if (!fsutil::readFile(liveAccountPath(u), raw) || raw.empty()) {
        err = "could not read account.dat";
        return false;
    }
    std::string text(raw.begin(), raw.end());
    if (text.rfind("AccountInstance_", 0) != 0) {
        err = "account.dat has an unexpected format, nothing was changed";
        return false;
    }

    // Keep the linked account so it can be restored on its network later.
    if (!saveToSlot(u, u.tag, err)) {
        return false;
    }

    std::string out;
    bool sawPrincipal = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        size_t end = (nl == std::string::npos) ? text.size() : nl;
        std::string line = text.substr(pos, end - pos);
        std::string cr;
        if (!line.empty() && line.back() == '\r') {
            cr = "\r";
            line.pop_back();
        }
        size_t eq = line.find('=');
        if (eq != std::string::npos) {
            std::string key = line.substr(0, eq);
            std::string value = line.substr(eq + 1);
            if (keyIn(key, kClearedKeys)) {
                value.clear();
            } else if (keyIn(key, kZeroedKeys)) {
                value = "0";
                sawPrincipal |= key == "PrincipalId";
            } else if (keyIn(key, kZeroFilledKeys)) {
                value.assign(value.size(), '0');
            }
            line = key + "=" + value;
        }
        out += line + cr;
        if (nl != std::string::npos) {
            out += '\n';
        }
        pos = end + 1;
    }
    if (!sawPrincipal) {
        err = "account.dat has no PrincipalId, nothing was changed";
        return false;
    }

    if (!writeLive(u, std::vector<uint8_t>(out.begin(), out.end()), err)) {
        return false;
    }
    // The user is unlinked now; the next launch tags it with the boot network
    // and, once a new account is linked, asks which network it is on.
    std::remove(tagPath(u).c_str());
    u.tag = -1;
    u.networkAccount = false;
    return true;
}
