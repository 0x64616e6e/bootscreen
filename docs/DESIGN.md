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

## Early userspace

FreeBSD has no Este-style initramfs. The intended service starts after
`mountcritlocal` and `var_run`, before `netif`. `/etc/local.rc.subr` reports
real rc steps; a network service reports address acquisition without delaying
the greeter; a display service reports when greetd starts πWM. These service
files are not part of the vertical-slice host installation and are not
installed yet.

## πWM hand-off

The daemon remembers its framebuffer ID. Before each frame it reads GETCRTC.
A nonzero, different framebuffer ID means another display owner has produced
a frame: the daemon marks the screen stage complete and exits. Otherwise it
writes its own framebuffer with SETCRTC. This avoids a persistent master
claim and avoids drawing over πWM.

If πWM never replaces the framebuffer, a 15-second timeout reports a visible
failure instead of leaving a blank screen. If πWM fails after its first
frame, recovery belongs to greetd/session management, not this daemon.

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
