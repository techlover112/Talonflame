/*  Talonflame Switcher — per-user, per-network account.dat slots
    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later

    Layout on the SD card:
      sd:/wiiu/talonflame/accounts/<persistentId>/<network>.dat  saved slot
      sd:/wiiu/talonflame/accounts/<persistentId>/current.txt    network the
                                                               live account.dat
                                                               belongs to
*/
#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr int NETWORK_COUNT = 3; // matches enum tlnf_profile
const char *networkName(int net);  // "Nintendo Network", ...
const char *networkKey(int net);   // "nintendo", ...

struct User {
    uint8_t slot = 0;
    uint32_t persistentId = 0;
    std::string name;
    bool networkAccount = false; // the live account.dat has an account in it
    int tag = -1; // network the live account.dat belongs to, -1 = unknown
    bool hasSaved[NETWORK_COUNT] = {}; // slot file exists and has an account in it
};

// Mounts the MLC through Mocha and initializes nn::act. Returns an error
// string, empty on success.
std::string accountsInit();
void accountsShutdown();

std::vector<User> enumerateUsers();
void refreshUser(User &user);

bool setTag(User &user, int net);
// Copies the live account.dat into the user's slot for `net`. Fails, leaving
// the slot alone, if the live file has no account in it.
bool saveToSlot(User &user, int net, std::string &err);
// Saves the live account.dat to its current network's slot (if it has an
// account and is for a different network than `net`), then writes slot `net`
// over it and retags the user. Fails if the slot has no account in it or was
// saved from another user. Takes effect after a restart.
bool restoreSlot(User &user, int net, std::string &err);
// Moves the user to network `target`: saves the live account to its slot and
// restores the saved one, if any. Returns what happened, for the result screen.
std::vector<std::string> switchUser(User &user, int target);
// Saves the live account.dat to the user's current network slot, checks the
// copy, then deletes the live account.dat so the user can link a new
// account. Takes effect after a restart.
bool unlinkLive(User &user, std::string &err);
