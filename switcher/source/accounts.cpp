/*  Talonflame Switcher — per-user, per-network account.dat slots
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "accounts.h"
#include "fsutil.h"

#include <coreinit/filesystem_fsa.h>
#include <mocha/mocha.h>
#include <nn/act.h>

#include <cstdio>
#include <cstdlib>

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

// Last value of `key` in an account.dat ("Key=value" lines), empty if absent.
static std::string accountValue(const std::vector<uint8_t> &data, const std::string &key) {
    const std::string text(data.begin(), data.end());
    const std::string prefix = key + "=";
    std::string value;
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) {
            end = text.size();
        }
        if (text.compare(pos, prefix.size(), prefix) == 0) {
            value = text.substr(pos + prefix.size(), end - pos - prefix.size());
            while (!value.empty() && (value.back() == '\r' || value.back() == ' ')) {
                value.pop_back();
            }
        }
        pos = end + 1;
    }
    return value;
}

// An account.dat exists for unlinked users too, just with an empty AccountId.
static bool isLinked(const std::vector<uint8_t> &data) {
    return !accountValue(data, "AccountId").empty();
}

static bool belongsTo(const User &u, const std::vector<uint8_t> &data) {
    std::string pid = accountValue(data, "PersistentId");
    return !pid.empty() && strtoul(pid.c_str(), nullptr, 16) == u.persistentId;
}

// Swapped files must reach the MLC before the console restarts.
static void flushVolumes() {
    FSAInit();
    FSAClientHandle client = FSAAddClient(nullptr);
    if (client <= 0) {
        return;
    }
    Mocha_UnlockFSClientEx(client);
    FSAFlushVolume(client, "/vol/external01");
    FSAFlushVolume(client, "/vol/storage_mlc01");
    FSADelClient(client);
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
        // A slot file without an account in it counts as empty.
        std::vector<uint8_t> data;
        u.hasSaved[n] = fsutil::readFile(slotPath(u, n), data) && isLinked(data);
    }
    // Trust the live file over nn::act, which still reports the old account
    // between a swap and the restart.
    std::vector<uint8_t> live;
    bool liveRead = fsutil::readFile(liveAccountPath(u), live) && !live.empty();
    u.networkAccount = liveRead ? isLinked(live) : nn::act::IsNetworkAccountEx(u.slot);
    u.tag = -1;
    std::string t;
    if (fsutil::readText(tagPath(u), t)) {
        for (int n = 0; n < NETWORK_COUNT; n++) {
            if (t == kKeys[n]) {
                u.tag = n;
            }
        }
    }
    // A tag describes a linked account. Without one it is stale, and keeping
    // it would mislabel whatever account gets linked next.
    if (liveRead && !u.networkAccount && u.tag >= 0) {
        std::remove(tagPath(u).c_str());
        u.tag = -1;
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
    std::vector<uint8_t> live;
    if (!fsutil::readFile(liveAccountPath(u), live) || live.empty()) {
        err = "could not read account.dat";
        return false;
    }
    // Never replace a saved account with a file that has no account in it.
    if (!isLinked(live)) {
        err = "this user has no linked account";
        return false;
    }
    if (!fsutil::makeDirs(userDir(u))) {
        err = "could not create " + userDir(u);
        return false;
    }
    if (!fsutil::writeFileVerified(slotPath(u, net), live)) {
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
    bool hadOriginal = fsutil::readFile(liveAccountPath(u), original) && !original.empty();
    if (!fsutil::writeFileVerified(liveAccountPath(u), data)) {
        if (hadOriginal) {
            fsutil::writeFileVerified(liveAccountPath(u), original);
            err = "writing account.dat failed; original put back";
        } else {
            err = "writing account.dat failed";
        }
        flushVolumes();
        return false;
    }
    flushVolumes();
    return true;
}

bool restoreSlot(User &u, int net, std::string &err) {
    std::vector<uint8_t> slotData;
    if (!fsutil::readFile(slotPath(u, net), slotData) || slotData.empty()) {
        err = std::string("no saved ") + networkName(net) + " account for this user";
        return false;
    }
    if (!isLinked(slotData)) {
        err = std::string("the saved ") + networkName(net) + " file has no account in it";
        return false;
    }
    if (!belongsTo(u, slotData)) {
        err = std::string("the saved ") + networkName(net) + " file is for a different user";
        return false;
    }

    // The only copy kept of the account being swapped out is the one in its
    // own network's slot, so it has to get there first. An unlinked user has
    // nothing to keep.
    std::vector<uint8_t> live;
    if (fsutil::exists(liveAccountPath(u)) && !fsutil::readFile(liveAccountPath(u), live)) {
        err = "could not read the current account.dat";
        return false;
    }
    if (isLinked(live)) {
        if (u.tag < 0) {
            err = "mark which network the live account is for first";
            return false;
        }
        if (u.tag != net && !saveToSlot(u, u.tag, err)) {
            return false;
        }
    }
    if (!writeLive(u, slotData, err)) {
        return false;
    }
    u.networkAccount = true;
    setTag(u, net);
    return true;
}

std::vector<std::string> switchUser(User &u, int target) {
    const std::string who = u.name + ": ";
    const std::string net = networkName(target);
    std::string err;

    if (!u.networkAccount) {
        if (!u.hasSaved[target]) {
            return {who + "not linked, no saved " + net + " account"};
        }
        if (!restoreSlot(u, target, err)) {
            return {who + err};
        }
        return {who + "linked to saved " + net + " account"};
    }
    if (u.tag == target) {
        return {who + "already set up for " + net};
    }
    if (u.tag < 0) {
        return {who + "network unknown, skipped"};
    }
    if (u.hasSaved[target]) {
        if (!restoreSlot(u, target, err)) {
            return {who + err};
        }
        return {who + "switched to saved " + net + " account"};
    }
    if (!saveToSlot(u, u.tag, err)) {
        return {who + "could not save to its slot (" + err + "), skipped"};
    }
    return {who + "no saved " + net + " account;",
            "    kept current one (it will not sign in there)"};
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

    // Keep the linked account in its network's slot, and make sure the copy
    // there matches before the live file goes away.
    if (!saveToSlot(u, u.tag, err)) {
        return false;
    }
    std::vector<uint8_t> live, saved;
    if (!fsutil::readFile(liveAccountPath(u), live) || !fsutil::readFile(slotPath(u, u.tag), saved) ||
        live.empty() || live != saved) {
        err = "the slot copy could not be verified, nothing was deleted";
        return false;
    }

    // Unlink by deleting account.dat outright; the system starts the user
    // over without a linked account after the restart.
    if (std::remove(liveAccountPath(u).c_str()) != 0 || fsutil::exists(liveAccountPath(u))) {
        err = "could not delete account.dat";
        return false;
    }
    std::remove(tagPath(u).c_str());
    flushVolumes();
    u.tag = -1;
    u.networkAccount = false;
    return true;
}
