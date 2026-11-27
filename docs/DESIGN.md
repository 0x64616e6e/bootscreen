# bootscreen design

## Boundary

The component needs no new kernel ABI. It talks directly to efidrm with the
vendored DRM structs, reads native FreeBSD evdev keyboards, and uses a
root-only Unix `SOCK_SEQPACKET` control socket. It renders into one dumb
buffer and uses SETCRTC for each frame; efidrm's copy cost makes this viable
without DIRTYFB.

The normal socket is `/var/run/bootscreen/boot.sock`, mode `root:wheel 0600`.
Each connection carries one request and one response. Requests begin with
`V1`, end with a newline and are at most 1024 bytes. Invalid UTF-8, controls,
unknown commands/stages and oversize messages are rejected. IPC failure must
not stop the boot.

```text
V1 STAGE <machine|disk|system|data|network|services|screen> <run|ok|fail|off> [text]
V1 SAY <boot|rc> <info|warn|error> [text]
V1 FAIL [text]
V1 HOLD <reboot|poweroff|stay> <seconds> [text]
V1 PING
V1 QUIT
```

Responses are `OK`, `OK 1` (PING), or `ERR <code> <text>`. `screen ok` is
rejected: only a real framebuffer replacement may complete that stage.

Stages pulse while running and finish only on events. Several can run at once.
Failure switches to the log view and exposes the reason. Esc toggles icons and
logs. In failure mode any key cancels a pending countdown; R restarts and P
powers off. Unattended HOLD expiry performs the selected action.

## Loader presentation and metadata

The stock FreeBSD Lua loader loads kaiseki's native framebuffer drawing code.
Its entry point runs the stock `efi-autoresizecons` command when UEFI starts in
text mode, unless a serial console or `kaiseki_gop="NO"` requests fallback;
explicit firmware text mode is still respected by that command.

Stock bhyve advertises a serial console through both UEFI and an unconditional
ACPI SPCR table, which prevents the stock loader from entering graphics mode.
The test fixture therefore builds the same native loader with an opt-in patch:
`kaiseki_gop="force"` sets `efi_force_graphics=YES` for EFI rendering only.
It does not alter kernel console selection, and normal serial configurations
still fall back. The patch is not required merely to run the early-`rc` daemon,
and the bhyve installer replaces only the guest ESP's loader.

`mkbootscreen.py` reads `src/assets.h` and generates the loader's initial PNG
from the same glyph and icon masks as the daemon. Both paths centre `Este
Workstation` at the same coordinates in πWM's `#FFB000` accent, with no separate
emblem. The early-frame checker samples the solid accent glyph pixels. The
480x200 panel is centred at the same coordinates and has only the machine icon
lit. The bootscreen path arms `boot_mutemsgs`, not `boot_mute`: the latter makes
a `vt`-capable kernel
draw its built-in FreeBSD logo and later forces a console redraw.
`boot_mutemsgs` suppresses messages without entering that splash path. It also
sets `hw.syscons.disable=1`, which marks the UEFI VT framebuffer backends
`CN_DEAD`; efidrm remains the only display owner. This tunable is set only for
the bootscreen path, so verbose and single-user fallback keeps VT available. No
`vt` splash or kernel patch is used. Between kernel entry and early `rc`, this is a
static frame; meaningful kernel-phase events would require separate kernel
instrumentation.

Immediately before every boot through the wrapped stock boot path, the loader
arms four dotted environment variables, which FreeBSD exports through `kenv`:

| Variable | Loader source |
| --- | --- |
| `bootscreen.release` | `USERLAND_VERSION` in the selected root's `/bin/freebsd-version` |
| `bootscreen.be` | dataset in `currdev` |
| `bootscreen.disk` | device in `loaddev`; for `zfs:`, the pool component of the boot environment |
| `bootscreen.gop` | `screen.width`, `screen.height` and `screen.depth`, formatted as `WIDTHxHEIGHTxDEPTH` |

Loader Lua does not expose a ZFS pool's physical member device. Consequently
`bootscreen.disk` is the pool name on a normal ZFS boot, not a fabricated disk
name. Values are limited to 200 bytes and control characters are replaced with
`?`. Early `rc` uses all four values in its stage/event text. A failed loader
boot restores the previous variables; a successful boot does not return.

The graphical loader frame normally requires a non-serial framebuffer console
and both kaiseki and generated bootscreen assets; explicit force overrides only
the firmware serial detection for EFI rendering. `bootscreen_loader="NO"`
disables it.
Verbose, single-user, serial, missing-asset and other existing kaiseki fallback
paths retain the stock loader presentation. Metadata arming is independent of
image availability, so those fallbacks do not restore hard-coded metadata.

## Early userspace

FreeBSD has no Este-style initramfs. `rc/bootscreen` starts after
`mountcritlocal` and `cleanvar`, before `netif`. Starting before `cleanvar`
would unlink the socket and event log. `/etc/local.rc.subr` reports each real
`rc_trace` step without editing `rc` or the services. The daemon renders and
presents its first frame before creating the control socket, so a successful
PING means the initial SETCRTC cannot starve immediate metadata requests. The
client uses a 250-ms response timeout; `rc` makes at most 20 PING attempts and
five bounded attempts for each essential metadata message. `bootscreen_network`
checks the current address once and then watches for later acquisition without
delaying the greeter. `bootscreen_display` requires `LOGIN` and runs before
`greetd`, so the display event precedes πWM. The default missing-frame timeout
is 45 seconds and can be changed with `BOOTSCREEN_SCREEN_TIMEOUT` or the
`bootscreen_screen_timeout` rc.conf variable; the intentional failure test uses
15 seconds. Guest tests install these files only in the test guest; host
installation is tracked separately in the development plan.

## Runtime console isolation

Normal bootscreen boots leave `kern.consmute=1`, so direct kernel console writes
remain suppressed while πWM owns the framebuffer; kernel messages are still
retained in the message buffer and `dmesg`. Panic handling may deliberately
unmute the console.

FreeBSD's stock syslog configuration independently sends warnings to
`/dev/console` and emergencies to every terminal. That userspace path bypasses
`kern.consmute`. The graphical host therefore routes both destinations to
`/var/log/console.log` (already rotated by stock `newsyslog.conf`) and reloads
syslogd. No process should retain `/dev/console` open afterwards.

`hw.syscons.disable` removes `/dev/ttyv0` on UEFI, but seatd independently
requires that node for VT session management. A no-VT boot therefore also uses
`LIBSEAT_BACKEND=noop` for πWM and disables `seatd_enable`. This is not an
optional backend change: leaving seatd enabled would make greetd repeatedly fail
to produce its first frame. The no-op backend performs no permission delegation,
so `/etc/devfs.conf` must also set `own input/event* root:video` and
`perm input/event* 0660`, allowing the existing video group to read and write
keyboards and mice.

## πWM hand-off

The daemon remembers its framebuffer ID. Before each frame it reads GETCRTC.
A nonzero, different framebuffer ID means another display owner has produced
a frame: the daemon marks the screen stage complete and exits. Otherwise it
writes its own framebuffer with SETCRTC. This avoids a persistent master
claim and avoids drawing over πWM.

If πWM never replaces the framebuffer, the 45-second default timeout (15 seconds
in the intentional failure test) reports a visible failure instead of leaving a
blank screen. If πWM fails after its first frame, recovery belongs to
greetd/session management, not this daemon.

## Vertical-slice verification

The bhyve driver exercises:

1. Stage events and the static 1920x1080 layout.
6. Real πWM/DRM+libinput startup, CRTC replacement and daemon exit.
7. No first πWM frame: visible failure and event log.
11. Failure countdown: any-key cancellation, R restart, P power-off and
    unattended restart.

The driver uses VNC screenshots and VNC KeyEvent injection, plus SSH process,
log and liveness checks. Acceptance is based on those runtime assertions:
bhyve VNC can retain stale dirty rectangles, so screenshots are not the sole
pixel oracle. Host installation is explicitly outside this slice.
