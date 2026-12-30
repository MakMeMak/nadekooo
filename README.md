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
- Built with Clang ThinLTO (Neutron Clang in CI)
- Simple LMK
- eBPF with JIT
- schedutil as the default CPU governor
- ZRAM with writeback, zstd support
- F2FS, EROFS, OverlayFS, exFAT, NTFS (read/write)
- Overclocked MT6765 CPU DVFS tables (baked into source)
- Camera ISP / camera3 timestamp queue fixes
- nt36xxx touchscreen fixes and enhancements
- IncFS and audit lifetime/stability fixes

## CPU overclock

CPU overclock is baked into the source tables (`mtk_cpufreq_opp_table.h` and
`mtk_cpufreq_opp_pv_table.h`), so every build uses the same OC values. There is
no runtime OC patch step.

- **L cluster:** 950 MHz minimum, up to 2501 MHz at 1.200 V
- **LL cluster:** 500 MHz minimum, up to 2000 MHz
- **CCI:** 300 MHz minimum, up to 1101 MHz (varies per speed bin)

## Root and SUSFS

The **NadekoSU** variant integrates [NadekoSU](https://github.com/dre698/NadekoSU)
at build time and applies the in-kernel SUSFS v2.4.0 patch
(`.github/scripts/susfs_patch_to_4.19.patch` via `.github/scripts/susfs_setup.sh`).

SUSFS hiding features:

- `sus_path` hiding (add, loop re-apply, per-app allow list filter)
- `sus_mount` mount hiding (mount ID and anonymous device spoofing, per-boot
  randomized ID bases, cleanup when storage is decrypted)
- `sus_kstat` stat/statx spoofing (inode, device, size, timestamps, blocks,
  mount ID, statfs)
- `open_redirect` and `sus_map` hiding
- `spoof_uname` and fake `/proc/cmdline` / `/proc/version` / utsname sysctls
- AVC log spoofing for the KernelSU domain (source and target contexts)
- `priority_uid_filter` and symbol hiding in `/proc/kallsyms`

SUSFS hardening included in the in-kernel patch:

- fsnotify mark destructor and correct watcher reference/teardown handling for
  the sdcard monitor
- NUL-termination and length validation on all user path inputs
- bounded, duplicate-free hidden path and kstat lists
- single-pass `packages.list` parsing for UID filters
- optional SUSFS logging (off by default, hot-path logs rate limited)
- statx result mask cleanup and correct `readlink()` length on redirected links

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

Telegram notifications: set the `TELEGRAM_BOT_TOKEN` and
`TELEGRAM_GROUP_CHAT_ID` secrets and every build posts its result — the
AnyKernel zip on success; on failure the build log plus the error lines.

## Notes

- `Documentation/filesystems/angelica-stability.md` documents the IncFS and
  audit lifetime audit for the Redmi 9C (angelica) kernel.
- The SUSFS patch is applied during CI; build scripts and patch live in
  `.github/scripts/`.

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
