#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
work=/tmp/efidrm-bhyve
results=${BOOTSCREEN_RESULTS:-/tmp/bootscreen-results}
address=192.168.56.2
ssh_opts="-o BatchMode=yes -o ConnectTimeout=2 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$work/known_hosts"
vm_pid=

mkdir -p "$results"

guest()
{
	ssh $ssh_opts "root@$address" "$@"
}

put()
{
	scp $ssh_opts "$1" "root@$address:$2"
}

wait_ssh()
{
	i=0
	while [ "$i" -lt 60 ]; do
		doas ifconfig tap0 inet 192.168.56.1/24 up
		if guest true 2>/dev/null; then
			return 0
		fi
		i=$((i + 1))
		sleep 2
	done
	echo "guest did not start SSH" >&2
	return 1
}

start_vm()
{
	doas bhyvectl --vm=efidrm-test --destroy >/dev/null 2>&1 || true
	doas ifconfig tap0 create inet 192.168.56.1/24 up 2>/dev/null || true
	doas bhyve -H -P -w -c 2 -m 2G \
		-s 0,hostbridge \
		-s 1,virtio-blk,"$work/disk.raw" \
		-s 2,virtio-net,tap0 \
		-s 29,fbuf,tcp=127.0.0.1:5900,w=1920,h=1080 \
		-s 30,xhci,tablet \
		-s 31,lpc \
		-l bootrom,/usr/local/share/edk2-bhyve/BHYVE_UEFI_CODE.fd,"$work/vars.fd" \
		efidrm-test >"$results/bhyve.log" 2>&1 &
	vm_pid=$!
	wait_ssh
	put "$root/bootscreen" /usr/local/bin/.bootscreen.new
	put "$root/bootscreenctl" /usr/local/bin/.bootscreenctl.new
	guest 'mv -f /usr/local/bin/.bootscreen.new /usr/local/bin/bootscreen && mv -f /usr/local/bin/.bootscreenctl.new /usr/local/bin/bootscreenctl'
}

wait_vm()
{
	if [ -n "$vm_pid" ]; then
		wait "$vm_pid" || true
		vm_pid=
	fi
}

stop_vm()
{
	guest 'shutdown -p now' 2>/dev/null || true
	wait_vm
}

cleanup()
{
	if [ -n "$vm_pid" ] && kill -0 "$vm_pid" 2>/dev/null; then
		doas kill "$vm_pid" 2>/dev/null || true
	fi
}
trap cleanup EXIT INT TERM

start_daemon()
{
	guest 'timeout 5 service bootscreen stop >/dev/null 2>&1 || true; timeout 5 service greetd stop >/dev/null 2>&1 || true; pkill -x bootscreen 2>/dev/null || true; pkill -x piwm 2>/dev/null || true; pkill -x greetd 2>/dev/null || true; sleep 1; rm -f /tmp/bootscreen.pid /tmp/bootscreen.log; nohup env BOOTSCREEN_SCREEN_TIMEOUT=15 /usr/local/bin/bootscreen >/tmp/bootscreen.log 2>&1 </dev/null & echo $! >/tmp/bootscreen.pid; sleep 1; kill -0 $(cat /tmp/bootscreen.pid)'
}

quit_daemon()
{
	guest '/usr/local/bin/bootscreenctl QUIT' || true
}

capture()
{
	python3 "$root/tools/vnc-capture.py" "$results/$1.png"
}

key()
{
	python3 "$root/tools/vnc-key.py" "$1"
}

[ -f "$work/disk.raw" ] || {
	echo "missing prepared guest: $work/disk.raw" >&2
	exit 1
}

echo "scenario 1: stage updates and static layout"
start_vm
start_daemon
guest '/usr/local/bin/bootscreenctl PING'
guest '/usr/local/bin/bootscreenctl STAGE disk ok "the boot disk: vda"'
guest '/usr/local/bin/bootscreenctl STAGE system ok "system: efidrmtest/ROOT/default"'
guest '/usr/local/bin/bootscreenctl STAGE data off "no separate data pool"'
guest '/usr/local/bin/bootscreenctl STAGE network run "waiting for an address"'
guest '/usr/local/bin/bootscreenctl STAGE services run "starting services"'
seen=no
for i in 1 2 3 4 5 6 7 8 9 10; do
	capture scenario1-immediate
	if python3 "$root/tools/check-stage-text.py" "$results/scenario1-immediate.png"; then
		seen=yes
		break
	fi
	sleep 0.1
done
[ "$seen" = yes ]
sleep 4
guest 'kill -0 $(cat /tmp/bootscreen.pid)'
quit_daemon
capture scenario1

echo "scenario 6: piwm CRTC hand-off"
guest 'rm -f /tmp/piwm.pid /tmp/piwm-handoff.log; nohup env HOME=/root XDG_RUNTIME_DIR=/tmp/piwm-runtime WLR_DRM_DEVICES=/dev/dri/card0 WLR_RENDERER=pixman LIBSEAT_BACKEND=noop /usr/local/bin/piwm --no-xwayland >/tmp/piwm-handoff.log 2>&1 </dev/null & echo $! >/tmp/piwm.pid; sleep 4; if kill -0 $(cat /tmp/bootscreen.pid) 2>/dev/null; then exit 1; fi; kill -0 $(cat /tmp/piwm.pid)'
capture scenario6
guest 'kill $(cat /tmp/piwm.pid) 2>/dev/null || true; sleep 1'

echo "scenario 7: piwm never produces a frame"
guest 'service greetd stop >/dev/null 2>&1 || true'
start_daemon
guest '/usr/local/bin/bootscreenctl STAGE screen run "starting the sign-in screen"'
sleep 16
guest 'kill -0 $(cat /tmp/bootscreen.pid); tail -n 1 /var/run/bootscreen/events.log'
quit_daemon
capture scenario7

echo "scenario 11: cancel countdown"
start_daemon
guest '/usr/local/bin/bootscreenctl STAGE services run "checking services"'
guest '/usr/local/bin/bootscreenctl STAGE services fail "services: simulated failure"'
guest '/usr/local/bin/bootscreenctl HOLD reboot 5'
sleep 1
key space
sleep 7
guest 'kill -0 $(cat /tmp/bootscreen.pid)'
quit_daemon
capture scenario11-cancel

echo "scenario 11: R restarts"
start_daemon
guest '/usr/local/bin/bootscreenctl STAGE services fail "services: restart key test"'
guest '/usr/local/bin/bootscreenctl HOLD reboot 20'
sleep 1
key r
wait_vm
start_vm

echo "scenario 11: P powers off"
start_daemon
guest '/usr/local/bin/bootscreenctl STAGE services fail "services: power-off key test"'
guest '/usr/local/bin/bootscreenctl HOLD poweroff 20'
sleep 1
key p
wait_vm
start_vm

echo "scenario 11: unattended restart"
start_daemon
guest '/usr/local/bin/bootscreenctl STAGE services fail "services: unattended restart test"'
guest '/usr/local/bin/bootscreenctl HOLD reboot 2'
wait_vm

echo "PASS: bootscreen scenarios 1, 6, 7 and 11 (including cancel, R, P and expiry)"
