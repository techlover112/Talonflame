/*  Talonflame — wafel_inkay embedded configuration block.

    The config lives in the plugin's .data section, tagged with a magic
    string. The Talonflame switcher app edits the .ipx file on the SD card
    in place (it searches for the magic and rewrites the fields), so the
    selected profile persists and is applied at the next boot by minute.

    Copyright 2026 Talonflame contributors
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef TLNF_CONFIG_H
#define TLNF_CONFIG_H

#include <stdint.h>

#define TLNF_MAGIC "TLNFCFG1"
#define TLNF_MAGIC_LEN 8

enum tlnf_profile {
    TLNF_PROFILE_NINTENDO  = 0, /* no patches at all */
    TLNF_PROFILE_BREWTENDO = 1,
    TLNF_PROFILE_PRETENDO  = 2,
};

typedef struct {
    char     magic[TLNF_MAGIC_LEN]; /* "TLNFCFG1", NOT NUL-terminated */
    uint32_t struct_version;        /* 1 */
    uint32_t profile;               /* enum tlnf_profile */
    uint32_t reserved[2];           /* unused; were ssl_mode and flags up to v1.3.0 */
} tlnf_config_t;

/* File-offset layout (all fields big-endian in the .ipx file):
 *   +0x00 magic
 *   +0x08 struct_version
 *   +0x0C profile
 *   +0x10 reserved (kept so older .ipx files and switchers stay compatible)
 */

extern volatile tlnf_config_t tlnf_config;

#endif /* TLNF_CONFIG_H */
