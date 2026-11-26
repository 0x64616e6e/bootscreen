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

## Later

1. Loader presentation and metadata hand-off.
2. Additional resolutions, malformed IPC, missing assets and serial fallback.
3. ZFS health counting, recovery and fallback policy (separate component).
4. Host installation only after the agreed guest acceptance matrix passes.
