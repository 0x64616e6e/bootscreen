# Development plan

Every milestone is documented and committed with its verification result.
Host installation is a separate milestone and must not happen before the
vertical slice passes in bhyve.

## Vertical slice — verified 2026-11-26

- [x] Native daemon and multicall IPC client build as static FreeBSD ELFs.
- [x] Seven-stage icons, pulse, logs and failure view.
- [x] Versioned root-only `SOCK_SEQPACKET` protocol.
- [x] Direct efidrm dumb-buffer rendering and CRTC replacement detection.
- [x] Native evdev failure keys and reboot/power-off actions.
- [x] Automated bhyve driver for scenarios 1, 6, 7 and 11.
- [x] Complete automated run passes with no manual fixes between scenarios.
- [x] Commit the verified vertical slice.

**Verification.** `make` produces statically linked FreeBSD 15.1 ELFs.
`tools/bhyve-slice.sh` completed scenarios 1, 6, 7 and 11 against those exact
binaries: stage events and layout, πWM CRTC hand-off, missing-frame failure,
countdown cancellation, R, P and unattended restart. The test uses SSH for
liveness/log/CRTC assertions and VNC for screenshots and keyboard injection.
Bhyve VNC can retain stale dirty rectangles, so screenshots are supporting
evidence, not the only pixel oracle. No host boot or service files changed.

## Early-rc integration — verified 2026-11-26

- [x] Early service after `cleanvar` with disk/system/network/service metadata.
- [x] Real per-script progress from `rc_trace`.
- [x] Network address completion and `REQUIRE: LOGIN` display event.
- [x] Configurable 45-second missing-frame timeout; 15 seconds for failure tests.
- [x] Real boot into πWM plus forced-greeter-failure and restored boot, with
  explicit event assertions.
- [x] Document and commit the integration without host installation.

**Verification.** `tools/bhyve-rc.sh` passes from a real boot: per-script
`rc_trace` events through `Starting greetd · 165 of 168`, network completion,
`Starting the sign-in screen`, and actual CRTC replacement. A forced invalid
DRM device produces `the sign-in screen did not produce a frame`; restoring
the configuration hands off normally. The original `tools/bhyve-slice.sh`
regression suite also passes scenarios 1, 6, 7 and 11 after its controlled
scenarios were isolated from the real services. No host boot files or
services changed.

## Loader presentation and metadata — verified 2026-11-27

- [x] Generate the loader's initial PNG from bootscreen's C asset masks.
- [x] Draw the same centred seven-icon frame with only machine lit.
- [x] Export release, boot environment, disk/pool and GOP through native `kenv`.
- [x] Preserve stock fallback and restore variables after a failed loader boot.
- [x] Build an opt-in graphics-only EFI override for bhyve's forced serial firmware.
- [x] Route default autoboot through the wrapped boot/metadata path.
- [x] Present the first daemon frame before PING opens the IPC readiness path;
  use bounded client and producer retries for essential metadata.
- [x] Pass loader-pixel, early-`rc`, metadata and πWM hand-off assertions in bhyve.
- [x] Document and commit the verified integration without host installation.

**Verification.** `tools/bhyve-loader.sh` passes a full-pixel comparison of the
loader against the generated 480x200 reference, then checks solid title glyphs
and exact icon state/geometry in the real early-`rc` frame. The guest reports
`release=15.1-RELEASE`, `be=efidrmtest/ROOT/default`, `disk=efidrmtest` (the
ZFS pool), and `gop=1920x1080x32`; the event log contains the same values.
`boot_mutemsgs=YES`, `boot_mute` is not enabled, the kernel `splash` variable is
absent, and πWM replaces the CRTC normally. The test builds and installs the
optional EFI graphics override only in the guest. `tools/bhyve-rc.sh` also
passes the normal, forced-failure and restored boots, and
`tools/bhyve-slice.sh` passes scenarios 1, 6, 7 and 11 on the final source. The
guest test itself does not alter host boot files.

## VNC boot recording — verified 2026-11-27

- [x] Read raw bhyve VNC framebuffer updates without a VNC client dependency.
- [x] Pipe wall-clock-timed RGB frames into FFmpeg's `libx264` encoder.
- [x] Release bhyve's `wait` state and record through the πWM greeter.
- [x] Save standalone VM and recording instructions in the user's home directory.

**Verification.** A complete graphical guest boot produced
`/tmp/bootscreen-results/vm-boot.mp4`: H.264, 1920x1080, 10 fps, 401 frames and
40.1 seconds. The video and extracted frames show the loader's seven-icon
screen, early-`rc` activity and the πWM greeter. A later full-refresh recording
also exposed overlapping text: `fill()` initialized its inner loop index to
itself rather than `x`, leaving old pixels in place. Correcting that one-line
renderer bug and installing the new binary in the guest produced a clean
early-`rc` frame and a clean greeter in
`/tmp/bootscreen-results/vm-boot-full-refresh.mp4`. The guest reached πWM with
`boot_mutemsgs=YES` and `gop=1920x1080x32`; no test VM remains running.

## No-VT graphical boot — verified in bhyve 2026-11-27

- [x] Set `hw.syscons.disable=1` only on the graphical bootscreen path.
- [x] Keep VT available for verbose and single-user recovery boots.
- [x] Run πWM with `LIBSEAT_BACKEND=noop` and disable seatd.
- [x] Grant the video group `0660` access to evdev through native `devfs.conf`.
- [x] Verify loader pixels, metadata, early-`rc`, and actual πWM hand-off with no
  `/dev/ttyv0` or seatd process.

**Verification.** The complete `tools/bhyve-loader.sh` suite passes. πWM
replaces bootscreen's CRTC at 130.48 seconds after all real services complete;
`/dev/ttyv0` does not exist and seatd is not running. Physical host verification
is recorded in the PIWM kernel milestone below.

## PIWM kernel without console backends — verified in bhyve and on host 2026-11-27

- [x] Derive `PIWM` from GENERIC without VT, VGA, syscons or splash backends.
- [x] Build the kernel outside `/usr/src` and the installed host kernel.
- [x] Add a repeatable guest-only install hook that preserves the stock kernel.
- [x] Pass loader, metadata, early-`rc`, πWM and kernel-identity checks in bhyve.
- [x] Install `/boot/kernel.piwm` and arm one-shot boot with GENERIC rollback.
- [x] Reboot and verify PIWM, πWM and absent VT devices on the physical host.

**Build verification.** FreeBSD's native `buildkernel` completed successfully in
837 seconds. The resulting 28 MB FreeBSD amd64 ELF has SHA-256
`014b91ffd5a1d2022ed74956b5c26fb85565cc4d107f38f47a32246141f7e9e6`.
The first harness attempt did not boot the custom kernel: rebuilding the EFI
loader removed the shared `build-obj` directory before `scp` could read the
image. EFI-loader objects now use `build-loader-obj`, and the test also stages
`kernel-under-test` before any loader build. The rebuild completed in 821
seconds with an identical SHA-256.

**Guest verification.** The complete `tools/bhyve-loader.sh` suite passes on
that exact image. The loader matches the reference pixels; early-`rc` shows the
correct release, pool, boot environment and 1920x1080x32 GOP metadata; and the
captured πWM greeter is clean after a real CRTC hand-off. The guest reports
`kern.ident=PIWM`, has neither `/dev/ttyv0` nor `/dev/consolectl`, runs no
seatd, and retains a non-empty `/boot/kernel/kernel.stock`. That guest run did
not change the host kernel or ESP.

**Host preparation.** `doas make installkernel INSTKERNNAME=kernel.piwm`
installed the complete 84 MB alternate kernel directory with ZFS modules. Its
kernel SHA-256 matches the tested image, and the GENERIC kernel hash is
unchanged. `/boot/nextboot.conf` contained `kernel="kernel.piwm"` before the
test boot. An initial `KODIR` attempt was rejected by FreeBSD's pkgbase safety
check before installing anything, so the documented command uses the supported
`INSTKERNNAME` mechanism instead.

**Physical host verification.** The one-shot boot runs `kern.ident=PIWM` from
`/boot/kernel.piwm/kernel`; the nextboot file was consumed. `/dev/ttyv0` and
`/dev/consolectl` are absent, `conscontrol` lists only serial `ttyu0`, and no
seatd process exists. The event log records correct 1920x1080x32, release, pool
and boot-environment metadata followed by πWM's CRTC replacement at 17.00
seconds. Only the `_greetd` πWM process has `/dev/dri/card0` open. The user
confirmed a clean physical greeter without noise, ghosting, scaling faults or
leaked kernel text. One optional efidrm ioctl, `0xc06864ce`, remains
unimplemented but did not prevent the greeter from starting.

## Persistent PIWM default — verified 2026-11-27

- [x] Confirm kernel and boot-environment recovery choices in the graphical menu.
- [x] Preserve the GENERIC-default configuration as inactive `pre-piwm` BE.
- [x] Install tracked `/boot/loader.conf.d/piwm.conf` selecting `kernel.piwm`.
- [x] Reboot and verify that the persistent default boots PIWM cleanly.

**Preparation.** The recovery BE was mounted and checked to contain a non-empty
GENERIC kernel and no `piwm.conf`, then unmounted. The installed selector matches
`bsdloader/kernel/piwm.conf` byte for byte. GENERIC remains available as `kernel`
in the boot menu.

**Persistent verification.** A subsequent reboot selected PIWM without a
`nextboot` file. VT device nodes remain absent, `pre-piwm` remains inactive, and
the user logged into a running `dann` πWM session with the no-op libseat backend
and no seatd. Persistent kernel selection and the complete graphical login are
both verified.

## Host rehearsal — verified 2026-11-27

- [x] Back up the existing host loader and `rc` configuration.
- [x] Install static binaries, native `rc` producers and kaiseki assets.
- [x] Preserve the stock EFI loader and leave the ESP unchanged.
- [x] Keep the bhyve-only graphics override out of the host configuration.
- [x] Verify service ordering, file modes and Lua syntax without starting over πWM.
- [x] Reboot and verify a clean loader-to-πWM sequence without `vt` splash/noise.

The first host boot reached πWM with correct release, boot-environment, pool
and GOP metadata. It exposed two host-only issues: `boot_mute` activated the
kernel's built-in `vt` logo and redraw path, and opening the event log before
creating its runtime directory lost the log. The source now uses
`boot_mutemsgs` and creates the directory first; the complete bhyve loader
acceptance test passes again. The second host boot produced the complete event
log and handed off at 17.11 seconds, but stock syslog destinations could still
write kernel warnings over πWM despite `kern.consmute=1`. The host now sends
those warnings and emergencies to `/var/log/console.log`; syslogd was restarted,
a warning-route self-test reached the file, and no process has `/dev/console`
open. The subsequent PIWM boot confirmed a clean physical greeter, as recorded
above.

## Este Workstation branding — verified in bhyve 2026-11-28

- [x] Replace the square and spaced FreeBSD title in both production paths.
- [x] Centre `Este Workstation` in πWM's `#FFB000` accent.
- [x] Build the native daemon and complete loader asset set.
- [x] Pass the complete bhyve loader/early-`rc` acceptance test.

`make` builds both static binaries. With `py312-pillow` installed, bsdloader's
`make all` and `make loader` complete, and `tools/bhyve-loader.sh` passes the
full loader-pixel comparison, early-`rc` yellow-glyph and exact icon checks,
all four `kenv` and event-log assertions, and the πWM hand-off. The verified
guest values remain `15.1-RELEASE`, `efidrmtest/ROOT/default`, pool
`efidrmtest`, and `1920x1080x32`. The captured loader, early-`rc` and greeter
frames were visually reviewed. The host ESP and installed assets were not
changed.

Before the guest run, `mkbootscreen.py` generated a 480x200 reference with 70
solid accent glyph pixels, no square or ink header, and seven unchanged icons.
Source assertions confirmed that the daemon and generator share the title,
coordinates and colour.

## Native mockup administration menu — verified in bhyve 2026-11-28

- [x] Port the yellow wordmark, two-pane layout, breadcrumbs and detail panel.
- [x] Preserve stock boot/kernel/BE/options/display/recovery handlers.
- [x] Add native recovery and power-off submenus and quiet-screen return.
- [x] Exercise every view and an isolated Continue boot in bhyve.

`tools/bhyve-loader.sh` now includes administration-menu navigation and rejects
any `kaiseki_menu_error`. It creates a guest-only second BE for the BE row,
waits for stable full-frame captures, and tests Continue from a fresh loader
boot. The complete suite passes loader pixels, menu navigation, early-`rc`
glyphs/icons, all metadata assertions and πWM hand-off. Main, kernel, BE,
options, recovery, power, quiet-return and greeter captures were reviewed.
The host's previous branding BE has not been promoted.

### Rendering performance — C backend justified (2026-11-28)

`tools/bhyve-loader.sh` now records keypress-to-changed-stable-frame latency.
Measured transitions were 13.091, 8.548, 12.811, 10.221, 7.706 and 8.162
seconds, plus 8.288 seconds for quiet-screen return. The complete loader,
menu, metadata, early-`rc` and πWM suite passed, but navigation is not
responsive. These preliminary timings used frame changes alone; later review
showed that the 0.5-second stability check could accept an intermediate view.
The final comparison below requires the expected detail-title pixels and amber
chevrons before accepting a stable frame.

The 135-string PNG cache was measured and rejected: it added assets and build
time without making the menu usable. It has been removed. In-place repaint
remains to avoid erase-before-text flicker. A 5–8 day C-backend spike is
justified: compose text and rows in memory, preserve the Lua menu and stock
handlers, and update a completed region with one `gfxfb_blt()` call.

The verified Lua and image assets were then installed in the existing
`este-branding-c5a6b74` BE, which was already running as `/`. Its daemon and
efidrm module were left unchanged. The staged `menu.lua` has SHA-256
`db17976260007c169db64fb240f3c51c31d8182991c9dd6780654d0c914d41d2`.
`bectl activate -t` armed another real review boot (`NT`), with
`efidrm-1068eb3` preserved as `R`. No real-boot promotion has happened.

## C whole-row rendering spike — verified in bhyve 2026-11-28

- [x] Compose complete selected/unselected rows in native C with one region blit.
- [x] Preserve UTF-8, mixed-style values, scaling, shadow framebuffer and Lua fallback.
- [x] Add `kaiseki_c_rows="NO"` for a matched Lua-only baseline.
- [x] Reject stale/intermediate views with detail-title and amber-chevron pixel checks.
- [x] Require pixel-identical C/Lua captures and a complete early-`rc`/πWM boot.
- [x] Extend composition beyond rows; keep host performance deployment gated on latency.

`row_render.c` is built into the isolated EFI loader without modifying
`/usr/src`; the Lua menu and stock handlers remain authoritative. The final C
and `BOOTSCREEN_C_ROWS=NO` runs both passed the complete acceptance suite. All
ten comparable 1920x1080 menu captures are pixel-identical. The checks caught
and fixed RGBA/BGRA order, mixed-style flattening and accent/border ordering.

| Transition | Lua rows | C rows |
| --- | ---: | ---: |
| Open main menu | 11.560 s | 8.657 s |
| First arrow to Kernel | 9.347 s | 5.370 s |
| Arrow to Boot environment | 5.581 s | 5.467 s |
| Enter Boot environment | 8.244 s | 8.261 s |
| Return/arrow to Boot options | 8.480 s | 8.258 s |
| Enter Boot options | 8.349 s | 8.309 s |
| Return/arrows to Recovery | 8.450 s | 8.424 s |
| Enter Recovery | 8.315 s | 8.342 s |
| Return/arrow to Power | 8.495 s | 11.899 s |
| Enter Power | 8.499 s | 13.714 s |
| Return to quiet screen | 12.842 s | 21.501 s |

These are single-run key-to-valid-stable-capture samples. Later entries include
queued Escape/redraw work and vary between runs. The 43% first-arrow improvement
is still 5.370 seconds, so the row primitive is not a usable performance fix by
itself. Keep it as correct infrastructure; proceed with a region composer for
all text/fill items and persistent framebuffer state rather than rewriting the
menu model or stock actions. Other scales and host deployment remain untested.

## Generic C text/region composer — verified, latency still blocked (2026-11-28)

- [x] Compose arbitrary Lua text runs over black or the existing framebuffer.
- [x] Add native solid fills and share one persistent region buffer/glyph cache.
- [x] Preserve the specialized row renderer and all Lua/stock menu behavior.
- [x] Add independent `kaiseki_c_regions="NO"` fallback and warm-cache navigation.
- [x] Pass both complete suites and obtain twelve pixel-identical capture pairs.
- [x] Instrument view/layout/cache/composition/blit costs before more optimization.
- [ ] Keep host BE deployment as a separate, explicitly requested validation step.

The final generic-C and pure-Lua runs both passed loader pixels, all real menu
transitions, quiet return, metadata, early-`rc` and πWM hand-off. Every one of
the twelve comparable menu captures is pixel-identical. The warm up/down checks
show that cold PNG reads are not the sole remaining bottleneck.

| Transition | Pure Lua | C regions |
| --- | ---: | ---: |
| Open main menu | 9.664 s | 12.704 s |
| First arrow to Kernel | 9.754 s | 7.695 s |
| Warm arrow back to Continue | 9.853 s | 6.057 s |
| Warm arrow to Kernel | 5.587 s | 5.874 s |
| Arrow to Boot environment | 6.675 s | 6.134 s |
| Enter Boot environment | 8.926 s | 7.868 s |
| Return/arrow to Boot options | 8.917 s | 9.276 s |
| Enter Boot options | 8.531 s | 9.201 s |
| Return/arrows to Recovery | 10.247 s | 8.890 s |
| Enter Recovery | 12.197 s | 8.908 s |
| Return/arrow to Power | 15.548 s | 9.117 s |
| Enter Power | 15.156 s | 8.971 s |
| Return to quiet screen | 24.127 s | 13.840 s |

The scenario total falls from 145.182 to 114.535 seconds (21%), but individual
samples vary and all interactions remain far too slow. Keep the verified native
composer; do not deploy it as a performance solution. The next step is direct
instrumentation of view construction, Lua layout, cache fills, composition and
`gfxfb_blt()` to establish where the remaining seconds are spent. The host boot
configuration and existing branding BE remain unchanged.

## Loader profiling and benchmark correction — verified 2026-11-28

- [x] Add opt-in native TSC counters for Lua view/layout/total render time.
- [x] Separately count PNG cache, composition/shadow, and `gfxfb_blt()` cycles.
- [x] Preserve all 19 frames by continuing the navigated VM in profile mode.
- [x] Replace Python per-pixel VNC conversion with Pillow's native BGRX decoder.
- [x] Repeat both C-region and pure-Lua full acceptance suites with fast capture.
- [x] Correct the earlier interpretation that external capture latency was render time.

`kaiseki_profile="YES"` is off by default. `BOOTSCREEN_PROFILE=YES` collects the
cumulative `kaiseki_profile_latest` record and the guest TSC frequency after a
real πWM hand-off. The final C run records 19 frames, 4,759 cache hits, 253
misses and 230 blits. Its internal costs are 635.374 ms cache, 116.393 ms
composition, 20.549 ms blitting, 66.025 ms view construction, 35.984 ms Lua
layout and 50.570 ms other/dispatch: 924.895 ms total, about 49 ms per frame.

With corrected VNC capture, warm arrows take 1.827/1.721 seconds with C versus
3.248/3.042 with Lua. The complete external scenario falls from 47.495 to
29.233 seconds (38%); quiet return falls from 10.692 to 5.832 seconds. External
numbers still include key injection, two captures and a 0.5-second debounce.
Both final suites pass and all twelve capture pairs are pixel-identical.

No further renderer optimization is justified by the current profile. The native
C composer is ready for a separate host boot-environment validation if
explicitly requested. No host files or boot selections were changed.

The full stage/transition tables are in `../bsdloader/menu/REPORT.md`.

## Host branding deployment — staged 2026-11-28

`este-branding-c5a6b74` was created from the validated `efidrm-1068eb3` BE.
Only the static `bootscreen`/`bootscreenctl` binaries, kaiseki Lua/assets and
`kaiseki.conf` were replaced in the new BE. The EFI loader, `rc` configuration,
kernel and efidrm module were not changed. The new daemon has SHA-256
`bff86c0aba312da8a41f2958fdbdf188af8fbc1580cc2a286cf344ef99f3cfb6`;
its loader frame is
`750856a337cd121cec5b9a4f549fc5ca6b7763cfb0d2832192d51294a6078622`,
identical to the bhyve-tested build. The active BE's files remain unchanged.

`bectl activate -t` armed one real test boot, with `efidrm-1068eb3` retained as
`NR` and the new BE as `T`. No reboot or promotion has happened yet. During the
loader's two-second quiet screen, Enter boots immediately; Space or any other
non-Enter key opens the administration menu.

## C renderer host one-shot — host boot verified 2026-11-28

`este-c-regions-1fc6d1c` was created from `este-branding-c5a6b74` and staged
from bsdloader commit `1fc6d1c`. Its `menu.lua` SHA-256 is
`83957728fd148125dfcd3782a4588d3cfa36f110968a5a038f5c9f1f607b0d51`; its
`paint.lua` SHA-256 is
`18f2ad48fc45485aed84de37aad6b70d359ec45b3b8b8c01ca54b9e8b6e8eae1`.
The tested PIWM kernel and existing boot configuration remain in the BE.

The shared ESP now has the bhyve-tested C loader as `EFI/BOOT/BOOTX64.EFI`,
SHA-256 `7a9f34f74d88aa0b915eab7d99368629d6b5d7395822a9222dc7781efd56c092`.
The independent stock loader is `EFI/ESTE/STOCK.EFI`, SHA-256
`c1280e14b7f4eaa7276b660fc740bd2745f529e8f19530d1b7b5e4bd90900e2d`,
byte-identical to `/boot/loader.efi`. Active UEFI entry `Boot0000` named
`Este Stock Recovery` points to that file. BootOrder is `0014,0000,...`: the C
loader first, stock recovery second. The fallback binary, active flag, device
and file path were verified, but a separate fallback boot has not been tested.

`bectl activate -t este-c-regions-1fc6d1c` armed exactly one test boot. The new
BE is `T`, `este-branding-c5a6b74` remains active `N`, and `efidrm-1068eb3`
remains recovery `R`. No reboot or persistent promotion has happened. If the C
loader fails, select `Este Stock Recovery` in firmware, then choose a known-good
BE from the stock loader.

**Physical verification.** The one-shot boot entered
`zroot/ROOT/este-c-regions-1fc6d1c`, which is now running as `N`;
`efidrm-1068eb3` remains `R`. The ESP C-loader hash still matches the tested
build, `kern.ident` is PIWM, GOP metadata is 1920x1080x32, and no
`kaiseki_menu_error` exists. There are no `/dev/ttyv0` or `/dev/consolectl`
devices. Early `rc` completed and recorded πWM display replacement at 13.66
seconds; the logged-in `dann` πWM process owns `/dev/dri/card0`. This verifies
the real host boot and hand-off, not a subjective menu-navigation test. No
persistent promotion was performed, and the independent stock entry remains
active and second in BootOrder.

The user reviewed the real graphical menu: navigation felt responsive with no
flicker. Only initial loading appeared to have a low frame rate, accepted for
this milestone. A separate early-`rc` observation identified that
`draw_icons()` suppresses every current stage's text for its first three
seconds, even when producers have already supplied text. The proposed minimal
correction is to show nonempty stage text immediately and delay only the
"waiting for..." fallback. No renderer change has been made for that observation
yet.

## Immediate early-rc stage text — verified in bhyve 2026-11-28

- [x] Show nonempty current-stage text immediately instead of suppressing it for
  three seconds; retain the delayed "waiting for..." fallback.
- [x] Keep elapsed-time suffix and delayed messages after their existing limits.
- [x] Assert immediate current-stage pixels in slice scenario 1.
- [x] Pass real normal, greeter-failure and restored early-`rc` boots.
- [x] Pass slice scenarios 1, 6, 7 and 11, including cancel, R, P and expiry.

The immediate capture displays `starting services` with 612 lit pixels in the
current-stage text band. The real failure screen and restored πWM hand-off were
visually reviewed. The fixed static daemon has SHA-256
`15d812831cc84865528cec1222413d45928089ea6e41412ca6a573a134a146ad`.

The slice fixture was updated to production's no-VT `LIBSEAT_BACKEND=noop` and
now uses bounded guest service stops plus stale guest-process cleanup. This
addresses fixture failures without changing the host. A bhyve firmware PS/2
mouse initialization error and a stale greeter stop were observed during test
setup; neither was caused by the renderer change.

**Host staging.** `este-immediate-text-c26bc57` was created from the running
C-renderer BE and contains the exact verified `bootscreen`/`bootscreenctl`
binaries. It is armed as `T` for one boot; `este-c-regions-1fc6d1c` remains the
running `N` BE and `efidrm-1068eb3` remains `R`. The C and stock ESP loader
hashes are unchanged, and stock recovery remains second in BootOrder. No host
reboot or persistent promotion has been triggered.

## Early-rc text host review and stalled-boot regression (2026-11-28)

**Physical result.** The one-shot boot ran the intended
`zroot/ROOT/este-immediate-text-c26bc57` BE with the PIWM kernel, 1920x1080x32
GOP metadata and no VT/consolectl devices. The C and stock ESP loader hashes
were unchanged. The installed daemon hash was exactly the bhyve-tested
`15d812831cc84865528cec1222413d45928089ea6e41412ca6a573a134a146ad`.
Early `rc` completed and πWM replaced the display at 13.83 seconds. The user
nevertheless reported no visible improvement: text seemed to start after
`netif`. This physical complaint is not marked fixed, and no new BE or
persistent promotion has been made.

The host event log supplies `starting services` at 4.76 seconds, starts `netif`
at 4.92 and finishes that stall at 11.83. Thus the events are early even though
the reported visible text is late. Host and guest use identical efidrm,
`bootscreen` and `bootscreenctl` hashes.

**Regression correction.** A real guest boot with a 20-second pre-`netif` delay
now exercises this case in `tools/bhyve-rc.sh`. Fresh VNC connections at 12 and
16 seconds both show the current service text (1369 and 1468 lit pixels in the
text band). The complete real suite also passes the normal πWM boot, the
visible greeter-failure timeout and the restored πWM hand-off. A/B captures pass
with the original efidrm module, so no kernel change is retained.

The persistent `vnc-record.py` connection can retain stale frames during this
early-boot stall even while fresh connections and driver readback contain the
new pixels. Main-loop and sampled GEM/EFI-framebuffer diagnostics confirmed
that drawing and scanout continued; all temporary diagnostics and the
experimental write fence were removed. Persistent recording is therefore not
valid evidence for this visual timing bug. Use fresh captures for this
regression; making long recordings refresh reliably remains separate tooling
debt.

The remaining open question is specific to the physical display review, not
missing early events or a reproducible rendering failure in bhyve. Do not stage
another identical host build as a purported fix. A physical-boot video or a
more precise description of what is visible during the 6.9-second `netif`
stall is the next useful evidence.

## Later

1. Additional resolutions, malformed IPC, missing assets and serial fallback.
2. ZFS health counting, recovery and fallback policy (separate component).
3. Identify and implement efidrm ioctl `0xc06864ce` if a native client needs it.
