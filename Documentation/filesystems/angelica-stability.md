# Redmi 9C (angelica) stability audit

> Historical audit: written against baseline
> `73844726277998b0d863b402fa2367c66074250e`. Several findings listed below
> were fixed later in `ab1d18e78` (SUSFS fsnotify/monitor lifetime, list
> bounds, duplicate pathname storage).

Reviewed Nadeko 4.19.325-cip138-st22 at
`73844726277998b0d863b402fa2367c66074250e`. This review covers the seven
reported resource-lifetime issues in filesystem notification and Android
storage paths. It does not certify every driver or predict device crash rates.

Both unmodified blossom defconfigs generated ARM64 MT6765 configurations
with IncFS, fsnotify and inotify enabled. Audit, dnotify and fanotify were
disabled. The vanilla workflow uses `blossom_noksu_defconfig`. The other
workflow imports an external driver and applies a separate patch during CI.
Generating the base config locally does not reproduce that integration.

## Seven reports

Line numbers below refer to the original
`.github/scripts/susfs_patch_to_4.19.patch`. These are read-only findings
about the optional patch. No implementation or build settings changed there.

| Report | Source evidence and limits |
| --- | --- |
| 1. Missing destructor | Confirmed for the mark at lines 4773–4815. The 4.19 operations table lacks `free_mark`. In `fs/notify/mark.c:211–218,246–250`, the last put of an unattached mark calls it unconditionally. A failed attachment can therefore lead to a null callback. A crash on every normal shutdown is unproven. |
| 2. Watcher references | Confirmed at lines 4702–4723 and 4799–4818. Successful setup retains the initial mark reference. Group cleanup drops its list reference, leaving the original mark and its group reference outstanding. The explicit inode and path have release calls in the cleanup worker. |
| 3. Initialization cleanup | Confirmed at lines 4725–4749 and 4844–4858. A group allocated before a failed directory watch has no matching destroy on that path. The inner watch helper does unwind the inode and path when attachment fails, subject to finding 1. |
| 4. Unbounded growth | Confirmed for the list at lines 2546–2591. Each accepted request appends a fixed-size entry. Repeats are possible and no local count limit or removal path was found. This concerns cumulative growth, not an unlimited individual allocation or proof of observed exhaustion. |
| 5. RCU waits | Qualified. Lines 2965–2966, 3043–3044, 4378–4380 and 4457–4459 wait synchronously before deferred reclamation. The extra wait is unnecessary for reclamation alone. A separate ordering requirement was not established. Lines 3280 and 3374 precede immediate frees and are excluded. See `include/linux/rcupdate.h:935–966`. |
| 6. Duplicate pathname | Confirmed at lines 2567–2568, 4929–4940 and 5211. Two 256-byte arrays in one entry receive the same string. This is redundant storage, not a separate leaked allocation. |
| 7. Ignored errors | Confirmed at lines 4813–4816 and 4853–4868. The monitor logs the directory setup result but returns success. Mark attachment errors lose their original code. Failure to start the worker is handled separately. |

## Independent components

All six in-tree fsnotify consumers provide a final mark destructor. The
optional `freeing_mark` and `free_group_priv` hooks have explicit guards.
The lookup and add paths in inotify drop their working references, including
the failed attachment path. The group event limit defaults to `UINT_MAX`
in the core, but inotify sets its queue limit and accounts watches. No
general fsnotify cap, callback fallback or SRCU change was warranted.

The reference proof is in `fs/notify/mark.c`. Initialization takes a
group reference and starts the mark at one. Attachment takes a list
reference and rolls it back on failure. Detachment releases the list
reference. Final destruction releases the group. See lines 211–218,
239–251, 404–405, 630–653 and 787–795, and `fs/notify/group.c:61–106`.

### Changes

- `fs/incfs/sysfs.c` now waits for the kobject release callback and frees
  the node on both setup failure and normal teardown. The callback only
  completes a wait. The old error path leaked the node and the normal path
  could free it after an interrupted wait. See `lib/kobject.c:641–700`.
- `fs/incfs/vfs.c` uses the last NUL-terminated name token while parsing.
  This removes leaked copies on repeated names and later parse failures,
  and avoids silently treating an allocation failure as an absent name.
  Slash conversion matches `lib/kobject.c`. The read log must fit the
  signed byte count in `fs/incfs/data_mgmt.h`. The largest representable
  request is 524287 pages at 4096 bytes per page. This is a representation
  limit, not a device memory budget. Large valid requests can still fail.
- `fs/incfs/data_mgmt.c` prepares the replacement buffer and sysfs node
  before changing live state. Failed remounts retain the original node,
  buffer and generation. Mount options no longer retain a stale pointer
  to the temporary name. The kobject owns the persistent name.
- `kernel/audit_watch.c` drops the initialized mark through the ordinary
  put path on failed attachment. Directly freeing the parent skipped its
  group put. This leaked a reference on a long-lived group, not the
  parent allocation. The watch initcall now returns its allocation error.
- `kernel/audit_fsnotify.c` and `kernel/audit_tree.c` reject new rules
  when their groups are unavailable and return the original init errors.
  Tree lookup buckets remain initialized. The existing audit failure
  policy is preserved. `audit_panic()` can return under the default
  print-only policy in `kernel/audit.c:310–323`.
- `tools/testing/selftests/filesystems/incfs/incfs_test.c` checks that a
  name collision actually fails and that a failed rename preserves the
  prior node. It also exercises repeated name options.
- This report is `Documentation/filesystems/angelica-stability.md`.

### Excluded source

The dormant `fs/sdcardfs` directory is absent from both `fs/Kconfig` and
`fs/Makefile`. Its defconfig line does not enable it. The inactive code
has unconditional cleanup after partial initialization, an unchecked OBB
path allocation, and an ignored configfs registration result in `main.c`
and `packagelist.c`. These are outside the linked angelica kernel. Its
fscrypt notifier APIs are also absent from the source. No changes were made
to this disconnected code or to device trees, clocks or defconfigs.

## Validation and limits

- Vanilla ARM64 `Image.gz` linked with ThinLTO. The default build also
  passed, including MT6765 and the configured dandelion overlay merge.
  The default overlay name comes from the shared defconfig. Gzip integrity
  passed. Image SHA-256 for this local run was
  `33d751243e66ecc9626a4ca6c5fa7ceae16805d91ef90bda174c130c4fb7b3e0`.
  Used Proton Clang 13 (9fb011b1), LLVM tools, GCC 14 host tools and
  LineageOS build tools (f61cfbcb). CI uses Neutron. The build emitted
  warnings including existing Kconfig selection conflicts, assembler
  detection and vendor warnings. No changed IncFS file emitted a build
  warning. No ZIP, boot test or Telegram workflow was run.
- Targeted ARM64 builds of `fs/incfs/` and `fs/notify/` passed before
  and after. In a separate output directory with audit, dnotify and
  fanotify enabled, audit_watch, audit_fsnotify, auditfilter and dnotify
  compiled. The full optional set failed both times. Missing
  `collect_paths` and `drop_collected_paths` prevent audit_tree compilation.
  Fanotify also references missing flags and helpers. Compiler error
  messages matched after normalizing locations. Only isolated tests
  exercised the changed audit tree functions. Neither component is
  included in the vanilla image.
- Sparse 0.6.4 compared 18 translation units against the base with the
  same headers and flags. No added diagnostics after line normalization.
  Both runs had 51 warnings and 16 errors, including LTO macro parsing,
  address-space comparisons, lock annotations and the missing tree APIs.
  Proton Clang lacks its static analyzer. Kernel checkpatch and Git
  whitespace checks passed for the code changes.
  With this report included, checkpatch also issued its generic reminder
  to review MAINTAINERS for a new file. No ownership changed.
- Temporary host harnesses compiled extracted functions with mocked
  kernel dependencies under ASan and UBSan. IncFS passed parsing, size
  boundaries, node reuse, removal, 1000 simulated allocation or registration
  failures and 502 deferred releases. Audit passed initialization failure
  handling, rule guards, 1000 failed attachments and a success case.
  Tracked allocations and references balanced. LeakSanitizer could not run
  under tracing. GCC analysis of the mocks flagged a potential parent leak
  and a pathname check. The trace passed through the freeing callback and
  the mock tree allocator aliased its input. These were not reproduced in
  the instrumented runs. These tests do not cover real kernel scheduling.
- Host Linux 6.18.64 passed 1000 inotify cycles and a bounded run of the
  repository dnotify event sample. All three IncFS selftest programs
  compiled with LZ4 1.10 headers and allowances for existing nonnull and
  OpenSSL deprecation diagnostics. They could not run here because IncFS
  is absent and the host lacks mount privileges.
- GNU patch dry-run passed with offsets using the workflow's patch format.
  Git apply checking alone rejected three absent new-file paths. No root
  integration was installed or tested. No Redmi 9C, KASAN, kmemleak,
  boot, battery or performance measurement was available.
