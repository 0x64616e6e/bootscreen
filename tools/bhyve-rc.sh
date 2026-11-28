#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
work=/tmp/efidrm-bhyve
results=${BOOTSCREEN_RESULTS:-/tmp/bootscreen-results}
address=192.168.56.2
opts="-o BatchMode=yes -o ConnectTimeout=2 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$work/known_hosts"
vm_pid=

mkdir -p "$results"

guest()
{
	ssh $opts "root@$address" "$@"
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
	return 1
}

run_vm()
{
	doas bhyvectl --vm=efidrm-test --destroy >/dev/null 2>&1 || true
	doas ifconfig tap0 create 2>/dev/null || true
	doas ifconfig tap0 inet 192.168.56.1/24 up
	doas bhyve -H -P -w -c 2 -m 2G \
		-s 0,hostbridge -s 1,virtio-blk,"$work/disk.raw" \
		-s 2,virtio-net,tap0 -s 29,fbuf,tcp=127.0.0.1:5900,w=1920,h=1080 \
		-s 30,xhci,tablet -s 31,lpc \
		-l bootrom,/usr/local/share/edk2-bhyve/BHYVE_UEFI_CODE.fd,"$work/vars.fd" \
		efidrm-test >"$results/bhyve-rc.log" 2>&1 &
	vm_pid=$!
}

start_vm()
{
	run_vm
	wait_ssh
	scp $opts "$root/bootscreen" "root@$address:/usr/local/bin/.bootscreen.new"
	scp $opts "$root/bootscreenctl" "root@$address:/usr/local/bin/.bootscreenctl.new"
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

wait_handoff()
{
	i=0
	while [ "$i" -lt 60 ]; do
		if guest 'pgrep -x piwm >/dev/null && ! pgrep -x bootscreen >/dev/null' 2>/dev/null; then
			return 0
		fi
		i=$((i + 1))
		sleep 1
	done
	guest 'cat /var/run/bootscreen/events.log' || true
	return 1
}

cleanup()
{
	if [ -n "$vm_pid" ] && kill -0 "$vm_pid" 2>/dev/null; then
		doas kill "$vm_pid" 2>/dev/null || true
	fi
}
trap cleanup EXIT INT TERM

[ -f "$work/disk.raw" ] || exit 1

start_vm
"$root/tools/bhyve-install-rc.sh"
scp $opts "$root/tools/bootscreen-test-netif.rc" "root@$address:/usr/local/etc/rc.d/bootscreen_test_netif"
guest 'chmod 555 /usr/local/etc/rc.d/bootscreen_test_netif'
stop_vm

echo "stalled rc boot: current-stage text stays visible before netif"
run_vm
sleep 12
python3 "$root/tools/vnc-capture.py" "$results/rc-pause-12s.png"
sleep 4
python3 "$root/tools/vnc-capture.py" "$results/rc-pause-16s.png"
python3 "$root/tools/check-stage-text.py" "$results/rc-pause-12s.png"
python3 "$root/tools/check-stage-text.py" "$results/rc-pause-16s.png"
wait_ssh
guest 'grep -q "Starting bootscreen_test_netif" /var/run/bootscreen/events.log && rm -f /usr/local/etc/rc.d/bootscreen_test_netif'
stop_vm

echo "full real boot: efidrm, rc producers, greetd and piwm"
start_vm
wait_handoff
guest 'grep -q "services: Starting" /var/run/bootscreen/events.log && grep -q "network: network:" /var/run/bootscreen/events.log && grep -q "the screen: starting" /var/run/bootscreen/events.log && cat /var/run/bootscreen/events.log'
python3 "$root/tools/vnc-capture.py" "$results/rc-normal.png"

echo "greeter failure boot: no first frame leaves a visible failure"
guest 'sysrc bootscreen_screen_timeout=15 && cp /usr/local/etc/greetd/config.toml /tmp/greetd-good.toml && sed -i "" "s|WLR_DRM_DEVICES=/dev/dri/card0|WLR_DRM_DEVICES=/dev/dri/missing|" /usr/local/etc/greetd/config.toml'
stop_vm
start_vm
sleep 22
guest 'pgrep -x bootscreen >/dev/null && grep -q "the sign-in screen did not produce a frame" /var/run/bootscreen/events.log && tail -n 8 /var/run/bootscreen/events.log'
python3 "$root/tools/vnc-capture.py" "$results/rc-failure.png"

echo "restore and verify normal hand-off"
guest 'sysrc bootscreen_screen_timeout=45 && mv /tmp/greetd-good.toml /usr/local/etc/greetd/config.toml'
stop_vm
start_vm
wait_handoff
guest 'tail -n 8 /var/run/bootscreen/events.log'
stop_vm

echo "PASS: real rc boot and greeter-failure boot"
