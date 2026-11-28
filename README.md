# bootscreen

A native FreeBSD graphical boot screen for efidrm: seven BeOS-style stage
icons driven by real events, a small IPC client, evdev failure keys and a
CRTC-based hand-off to πWM. No Linux compatibility layer, initramfs, Plymouth,
ZFSBootMenu or kernel `vt` patch is used.

Status: **vertical slice, real `rc` integration, loader hand-off, no-VT boot
and a custom PIWM kernel without console backends verified in bhyve and on the
physical host through both one-shot and persistent boots**. Static FreeBSD binaries pass scenarios 1,
6, 7 and 11, and a real boot produces per-script events, network/display stages
and a correct πWM hand-off. The native Lua loader draws the same initial frame
and exports release, boot environment, disk/pool and GOP metadata through
`kenv`. Forced greeter failure leaves a visible error and a restored
configuration boots normally.

## Build

Requires FreeBSD 15.1 and matching native headers. There are no library
dependencies beyond libc.

```sh
make
```

This builds `bootscreen` (the display daemon) and `bootscreenctl` (the IPC
client). The shared header is `Este Workstation` in πWM's `#FFB000` yellow.
`src/assets.h` contains the checked-in Este-derived glyphs and icons;
`include/efidrm_abi.h` is the vendored native DRM ABI.

## Test in bhyve

The test driver uses the prepared FreeBSD 15.1 UEFI guest at
`/tmp/efidrm-bhyve/disk.raw`. VT-x must be enabled. It starts and stops the
VM, installs only test binaries inside the guest, drives SSH and VNC, and
restarts or powers off the guest as each scenario requires.

```sh
tools/bhyve-slice.sh
```

Results and VNC screenshots go to `/tmp/bootscreen-results` (override with
`BOOTSCREEN_RESULTS`). Acceptance uses process, IPC, event-log and CRTC checks;
bhyve VNC can retain stale dirty rectangles, so screenshots are supporting
evidence rather than the sole pixel oracle. The host's boot configuration and
running πWM are not changed. The host has no bootscreen service installed by this command.

For the real `rc` integration test, including service progress, network and
greetd events, and the forced-greeter-failure boot:

```sh
tools/bhyve-rc.sh
```

For the loader-to-daemon test, build `../bsdloader` and run:

```sh
tools/bhyve-loader.sh
```

This checks the loader's initial frame against the PNG generated from the same
C masks, exercises the native two-pane administration menu and quiet-screen
return, observes the real early-`rc` metadata frame, asserts all four `kenv`
values and verifies the final πWM hand-off. `BOOTSCREEN_LOADER_DIR` overrides
the bsdloader checkout. The kaiseki build uses Pillow for its menu font assets;
the bootscreen frame generator and runtime need no third-party modules.

To run the same suite on the custom kernel without VT, VGA, syscons or splash,
set `BOOTSCREEN_KERNEL` to the image described in `../bsdloader/kernel/README.md`.
The hook preserves the guest's stock kernel and additionally checks the running
kernel identity and the absence of console device nodes. It never installs the
kernel on the host.

To record the bhyve console directly through VNC and FFmpeg, start the VM with
`wait` in its `fbuf` options, then run:

```sh
tools/vnc-record.py --duration 60 --fps 10 /tmp/efidrm-boot.mp4
```

The recorder releases the VM's `wait` state, reads raw VNC updates and pipes
RGB frames at a fixed wall-clock rate into FFmpeg's `libx264` encoder. It
requests complete framebuffer refreshes by default to avoid stale-text
ghosting. `--incremental` allows dirty-rectangle updates for lower bandwidth,
but can leave old text visible. Without `--duration`, stop it with Ctrl-C. Use `--host`, `--port` and `--fps` to override
the connection or frame rate.

See `docs/DESIGN.md` for the protocol and hand-off, and `docs/PLAN.md` for the
current verification record.
