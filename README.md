# Nadeko Kernel

Custom Linux 4.19 (non-GKI) kernel for the Xiaomi blossom family (MT6762 / MT6765).

## Devices

| Codename | Devices |
|---|---|
| `dandelion` | Redmi 9A, Redmi 9i, Redmi 9i Sport, Redmi 10A |
| `angelica` | Redmi 9C |
| `angelican` | Redmi 9C NFC |
| `cattail` | Redmi 9 Activ, Redmi 9 India, Redmi 9A Sport, Redmi 9AT |
| `angelicain` | POCO C3, POCO C31 |

## Features

- Linux 4.19.325 with CIP patches (`-cip138-st22`)
- Built with Clang LTO
- Simple LMK
- eBPF with JIT
- schedutil as the default CPU governor
- ZRAM with writeback, zstd support
- F2FS, EROFS, OverlayFS, exFAT, NTFS (read/write)

## Variants

Builds ship NadekoSU + SUSFS v2.4.0.

| Variant | Root | SUSFS | CPU OC |
|---|---|---|---|
| `nadekosu-susfs` | NadekoSU | ✓ | – |
| `nadekosu-susfs-oc` | NadekoSU | ✓ | ✓ |

OC builds raise the CPU L cluster to up to 2501 MHz at 1.200 V.

## Installation

1. Back up your current `boot` partition.
2. Download the zip for the variant you want.
3. Flash it from a custom recovery (AnyKernel3).
4. Reboot.
5. Install the [NadekoSU](https://github.com/dre698/NadekoSU) manager.

> Flash at your own risk. Keep the stock `boot.img` so you can restore it.

## Building

Builds run on GitHub Actions:

1. Fork this repository.
2. Open **Actions → Build Nadeko Kernel → Run workflow**.
3. Tick the variant(s) — `nadekosu_susfs_oc` is ticked by default, `nadekosu_susfs` is also available — and pick a compiler: `neutron` (default), `geopelia`, `crdroid`, `proton`, `zyc` or `greenforce`.
4. Download the zip from the run's artifacts.

Telegram notifications: set the `TELEGRAM_BOT_TOKEN` and `TELEGRAM_GROUP_CHAT_ID` secrets and every build posts its result — the AnyKernel zip on success; on failure the build log plus the error lines.

## Credits

- [Jujutsu kernel](https://github.com/Iam-nishan/Jujutsu-kernel) by Iam-nishan
- [sashimi kernel](https://github.com/zyexro/sashimi_kernel_xiaomi_blossom) by zyexro
- [Linux kernel](https://kernel.org) and the [CIP project](https://www.cip-project.org)
- [KernelSU](https://github.com/tiann/KernelSU)
- [susfs4ksu](https://gitlab.com/simonpunk/susfs4ksu) by simonpunk
- [AnyKernel3](https://github.com/osm0sis/AnyKernel3) by osm0sis
- Simple LMK by Sultan Alsawaf

## License

GPL-2.0. See [COPYING](COPYING).
