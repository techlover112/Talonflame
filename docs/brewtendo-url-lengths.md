# Brewtendo URL lengths in `url_patches_brewtendo[]`

`wafel_inkay` overwrites strings in IOS-NIM-BOSS `.rodata` in place. Each replacement must fit in the space of the Nintendo string it replaces: the original length, plus its terminating zero byte, rounded up to 4 bytes. Anything longer runs into whatever comes next.

`brewtendo.org` is one character longer than `nintendo.net`, so most Brewtendo URLs (taken from Bnkay) are one character too long.

## Status

The plugin uses Bnkay's official URLs, as listed under "Official URLs". The shorter names under "Shortened alternatives" were tried after v1.3.0 and then reverted, so the hostnames match the ones Bnkay uses.

## Official URLs (in use)

21 of the 26 entries are one character over the Nintendo original. The five that fit are the three `ecs`/`nus.wup.sh` entries and the two `idbe-wup` entries, which still point at Nintendo.

Most of the 21 still work by luck, because the extra byte lands in the zero padding after the original string. Six do not, and spill into whatever comes next:

| Address | Official URL | What it runs into |
|---|---|---|
| `0xE2282550` | `http://pushmore.wup.shop.brewtendo.org/pushmore/r/%s` | the `pushmo` URL at `0xE2282584`, directly after it (seen on hardware as a combined URL) |
| `0xE229A0D0` | `http://npns-dev.c.app.brewtendo.org/bst2.dat` | unknown data |
| `0xE22AB398` | `https://idbe-ctr.cdn.brewtendo.org/icondata/%02X/%016llX-%d.idbe` | unknown data |
| `0xE22B3EF8` | `https://ecs.c.shop.brewtendo.org` | unknown data |
| `0xE22B3F70` | `https://ias.c.shop.brewtendo.org/ias/services/IdentityAuthenticationSOAP` | unknown data |
| `0xE22B3FBC` | `https://cas.c.shop.brewtendo.org/cas/services/CatalogingSOAP` | unknown data |

## Shortened alternatives (not in use)

These follow the pattern Bnkay already uses for `ecs.wup.sh`:

- `shop` becomes `sh`.
- `app.` and `cdn.` are dropped.

Every new URL is no longer than the Nintendo original, so none of them depends on padding.

| Address | Shortened URL | Length (Nintendo → new) |
|---|---|---|
| `0xE2282550` | `http://pushmore.wup.sh.brewtendo.org/pushmore/r/%s` | 51 → 50 |
| `0xE229A0A0` | `http://npns-dev.c.brewtendo.org/bst.dat` | 42 → 39 |
| `0xE229A0D0` | `http://npns-dev.c.brewtendo.org/bst2.dat` | 43 → 40 |
| `0xE2281964` | `https://tagaya.wup.sh.brewtendo.org/tagaya/versionlist/%s/%s/%s` | 64 → 63 |
| `0xE22819B4` | `https://tagaya.wup.sh.brewtendo.org/tagaya/versionlist/%s/%s/latest_version` | 76 → 75 |
| `0xE2282584` | `http://pushmo.wup.sh.brewtendo.org/pushmo/d/%s/%u` | 50 → 49 |
| `0xE22825B8` | `http://pushmo.wup.sh.brewtendo.org/pushmo/c/%u/%u` | 50 → 49 |
| `0xE2299990` | `nppl.brewtendo.org` | 21 → 18 |
| `0xE229A600` | `https://pls.wup.sh.brewtendo.org/pls/upload` | 44 → 43 |
| `0xE229A6AC` | `https://npvk-dev.brewtendo.org/reports` | 41 → 38 |
| `0xE229A6D8` | `https://npvk.brewtendo.org/reports` | 37 → 34 |
| `0xE229B1F4` | `https://npts.brewtendo.org/p01/tasksheet/%s/%s/%s/%s?c=%s&l=%s` | 65 → 62 |
| `0xE229B238` | `https://npts.brewtendo.org/p01/tasksheet/%s/%s/%s?c=%s&l=%s` | 62 → 59 |
| `0xE22AB318` | `https://idbe-ctr.brewtendo.org/icondata/%02X/%016llX.idbe` | 60 → 57 |
| `0xE22AB398` | `https://idbe-ctr.brewtendo.org/icondata/%02X/%016llX-%d.idbe` | 63 → 60 |
| `0xE22B3EF8` | `https://ecs.c.sh.brewtendo.org` | 31 → 30 |
| `0xE22B3F30` | `https://ecs.c.sh.brewtendo.org/ecs/services/ECommerceSOAP` | 58 → 57 |
| `0xE22B3F70` | `https://ias.c.sh.brewtendo.org/ias/services/IdentityAuthenticationSOAP` | 71 → 70 |
| `0xE22B3FBC` | `https://cas.c.sh.brewtendo.org/cas/services/CatalogingSOAP` | 59 → 58 |
| `0xE22B3FFC` | `https://nus.c.sh.brewtendo.org/nus/services/NetUpdateSOAP` | 58 → 57 |

These entries need no shorter name:

- `0xE2282DB4`, `0xE22830A0`, `0xE22830E0` (`ecs`/`nus.wup.sh`): they already fit.
- `0xE22AB2D8`, `0xE22AB358` (`idbe-wup`): they still point at Nintendo.
- `0xE229DE0C` (`n.app.brewtendo.org`): it is one character over, but it ends exactly at the slot's padding boundary, so it does not spill. The companion and switcher also detect the network by comparing against this exact string, so renaming it would break detection.

## Caveat: the names must exist on Brewtendo's servers

Public DNS has nameservers for `brewtendo.org` but no address records, even for the hosts Bnkay uses today, like `ecs.wup.sh.brewtendo.org`. So no name, old or new, could be confirmed from here.

To use the shortened names, whoever runs Brewtendo's DNS has to add them, and the servers have to answer to them.

## How the lengths were derived

The Nintendo originals are Inkay's URLs with `pretendo.cc` swapped back to `nintendo.net`. Where two patched strings sit back to back, the gap between their addresses matches the original's length (with its zero byte, rounded up to 4) exactly. For example:

| Strings | Gap between addresses | Nintendo string, with its zero byte |
|---|---|---|
| `pushmore` → `pushmo` | 52 bytes | 52 bytes |
| `ecs.wup.shop` → `nus.wup.shop` | 64 bytes | 61 bytes, padded to 64 |
| `npvk-dev` → `npvk` | 44 bytes | 43 bytes, padded to 44 |
| `npts` (4 args) → `npts` (3 args) | 68 bytes | 66 bytes, padded to 68 |
