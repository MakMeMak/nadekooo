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
- Clang ThinLTO build (Neutron Clang in CI)
- Simple LMK
- eBPF with JIT
- schedutil CPU governor
- ZRAM with writeback and zstd
- F2FS, EROFS, OverlayFS, exFAT, NTFS (read/write)
- MT6765 CPU overclock baked into the DVFS tables:
  L cluster 950–2501 MHz at up to 1.200 V, LL cluster 500–2000 MHz,
  CCI 300–1101 MHz

## Root and SUSFS

The **NadekoSU** variant integrates [NadekoSU](https://github.com/dre698/NadekoSU)
and in-kernel SUSFS v2.4.0.

- `sus_path` hiding (add, loop, per-app allow list)
- `sus_mount` mount hiding (mount ID and device ID spoofing)
- `sus_kstat` stat/statx spoofing
- `open_redirect` and `sus_map`
- `spoof_uname`, fake `/proc/cmdline`, `/proc/version`
- AVC log spoofing
- `priority_uid_filter`, kallsyms symbol hiding

## Variants

| Workflow | Root | SUSFS | CPU OC |
|---|---|---|---|
| **Build Nadeko Kernel** | NadekoSU | v2.4.0 | ✓ |
| **Build Nadeko Kernel Vanilla** | – | – | ✓ |

## Installation

1. Back up your current `boot` partition.
2. Download the zip for the variant you want.
3. Flash it from a custom recovery (AnyKernel3).
4. Reboot.
5. For the NadekoSU variant, install the [NadekoSU](https://github.com/dre698/NadekoSU) manager.

> Flash at your own risk. Keep the stock `boot.img` so you can restore it.

## Building

Builds run on GitHub Actions:

1. Fork this repository.
2. Open **Actions → Build Nadeko Kernel → Run workflow** (NadekoSU + SUSFS + OC)
   or **Build Nadeko Kernel Vanilla** (no root / no SUSFS, OC baked in).
3. The finished zip is delivered to Telegram; the run keeps the build log.
4. Optional input `thread_id` selects the Telegram topic for build messages.

## Credits

- [Jujutsu kernel](https://github.com/Iam-nishan/Jujutsu-kernel) by Iam-nishan
- [sashimi kernel](https://github.com/zyexro/sashimi_kernel_xiaomi_blossom) by zyexro
- [Linux kernel](https://kernel.org) and the [CIP project](https://www.cip-project.org)
- [NadekoSU](https://github.com/dre698/NadekoSU)
- [KernelSU](https://github.com/tiann/KernelSU)
- [susfs4ksu](https://gitlab.com/simonpunk/susfs4ksu) by simonpunk
- [AnyKernel3](https://github.com/osm0sis/AnyKernel3) by osm0sis
- Simple LMK by Sultan Alsawaf

## License

GPL-2.0. See [COPYING](COPYING).
