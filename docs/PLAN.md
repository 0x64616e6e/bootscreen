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

## Later

1. Early-rc service declarations and real event producers.
2. Loader presentation and metadata hand-off.
3. Additional resolutions, malformed IPC, missing assets and serial fallback.
4. ZFS health counting, recovery and fallback policy (separate component).
5. Host installation only after the agreed guest acceptance matrix passes.
