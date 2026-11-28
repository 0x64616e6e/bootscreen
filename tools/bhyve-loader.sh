#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
loader=${BOOTSCREEN_LOADER_DIR:-$root/../bsdloader}
work=/tmp/efidrm-bhyve
results=${BOOTSCREEN_RESULTS:-/tmp/bootscreen-results}
assets=$loader/build/boot/images/kaiseki/bootscreen
address=192.168.56.2
opts="-o BatchMode=yes -o ConnectTimeout=2 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$work/known_hosts"
vm_pid=
menu_last_sum=

mkdir -p "$results"
rm -f "$results"/loader-attempt-*.png "$results"/early-attempt-*.png \
    "$results"/menu-*.png
if [ -n "${BOOTSCREEN_KERNEL:-}" ]; then
	cp "$BOOTSCREEN_KERNEL" "$results/kernel-under-test"
fi

guest()
{
	ssh $opts "root@$address" "$@"
}

run_vm()
{
	doas bhyvectl --vm=efidrm-test --destroy >/dev/null 2>&1 || true
	doas ifconfig tap0 create inet 192.168.56.1/24 up 2>/dev/null || true
	doas bhyve -H -P -w -c 2 -m 2G \
		-s 0,hostbridge -s 1,virtio-blk,"$work/disk.raw" \
		-s 2,virtio-net,tap0 -s 29,fbuf,tcp=127.0.0.1:5900,w=1920,h=1080 \
		-s 30,xhci,tablet -s 31,lpc \
		-l bootrom,/usr/local/share/edk2-bhyve/BHYVE_UEFI_CODE.fd,"$work/vars.fd" \
		efidrm-test >"$results/bhyve-loader.log" 2>&1 &
	vm_pid=$!
}

wait_ssh()
{
	i=0
	while [ "$i" -lt 75 ]; do
		doas ifconfig tap0 inet 192.168.56.1/24 up
		if guest true 2>/dev/null; then
			return 0
		fi
		i=$((i + 1))
		sleep 2
	done
	return 1
}

start_vm()
{
	run_vm
	i=0
	while [ "$i" -lt 6 ]; do
		sleep 5
		python3 "$root/tools/vnc-key.py" enter >/dev/null 2>&1 || true
		if guest true 2>/dev/null; then
			break
		fi
		i=$((i + 1))
	done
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
	i=0
	while [ -n "$vm_pid" ] && ps -p "$vm_pid" >/dev/null 2>&1 && [ "$i" -lt 30 ]; do
		sleep 1
		i=$((i + 1))
	done
	if [ -n "$vm_pid" ] && ps -p "$vm_pid" >/dev/null 2>&1; then
		doas bhyvectl --vm=efidrm-test --destroy >/dev/null 2>&1 || true
	fi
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

wait_frame()
{
	mode=$1
	output=$2
	i=0
	while [ "$i" -lt 60 ]; do
		if python3 "$root/tools/vnc-capture.py" "$results/loader-candidate.png" >/dev/null 2>&1; then
			if [ "$mode" = loader ] && [ $((i % 5)) -eq 0 ]; then
				cp "$results/loader-candidate.png" "$results/loader-attempt-$i.png"
			elif [ "$mode" = early ] && [ $((i % 2)) -eq 0 ]; then
				cp "$results/loader-candidate.png" "$results/early-attempt-$i.png"
			fi
			if [ "$mode" = early ]; then
				check='--early'
			else
				check=''
			fi
			if python3 "$root/tools/check-loader.py" "$assets/initial.png" \
			    "$results/loader-candidate.png" --metrics "$assets/metrics.lua" \
			    $check >"$results/$mode-check.log" 2>&1; then
				mv "$results/loader-candidate.png" "$output"
				cat "$results/$mode-check.log"
				return 0
			fi
		fi
		i=$((i + 1))
		sleep 1
	done
	cat "$results/$mode-check.log" 2>/dev/null || true
	return 1
}

menu_key()
{
	menu_started=$(python3 -c 'import time; print(time.monotonic())')
	python3 "$root/tools/vnc-key.py" "$1"
}

menu_capture()
{
	local previous= candidate= sum= valid=
	candidate="$results/menu-$1-candidate.png"
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 60; do
		python3 "$root/tools/vnc-capture.py" "$candidate" >/dev/null
		sum=$(sha256sum "$candidate")
		valid=
		if [ "$2" = quiet ]; then
			if python3 "$root/tools/check-loader.py" "$assets/initial.png" \
			    "$candidate" --metrics "$assets/metrics.lua" \
			    >"$results/menu-check.log" 2>&1; then
				valid=yes
			fi
		elif python3 "$root/tools/check-menu.py" "$candidate" --assets "$assets/.." \
		    --text "$2" >"$results/menu-check.log" 2>&1; then
			valid=yes
		fi
		if [ -n "$valid" ] && [ "$sum" != "$menu_last_sum" ] && [ "$previous" = "$sum" ]; then
			mv "$candidate" "$results/menu-$1.png"
			menu_last_sum="$sum"
			cat "$results/menu-check.log"
			python3 -c 'import sys,time; print("MENU_TIMING %s %.3fs" % (sys.argv[1], time.monotonic() - float(sys.argv[2])))' "$1" "$menu_started"
			return 0
		fi
		if [ -n "$valid" ]; then
			previous="$sum"
		else
			previous=
		fi
		sleep 0.5
	done
	cat "$results/menu-check.log" >&2
	echo "completed menu frame did not change and stabilize: $1" >&2
	return 1
}

cleanup()
{
	guest 'rm -f /etc/rc.d/bootscreen_test_hold /boot/loader.conf.d/bootscreen-test.conf' 2>/dev/null || true
	if [ -n "$vm_pid" ] && kill -0 "$vm_pid" 2>/dev/null; then
		doas kill "$vm_pid" 2>/dev/null || true
	fi
}
trap cleanup EXIT INT TERM

[ -f "$work/disk.raw" ] || exit 1
make -C "$loader" all BOOTSCREEN_DIR="$root"
make -C "$loader" loader

echo "install loader and a 120-second early-rc observation window in the guest"
start_vm
"$root/tools/bhyve-install-rc.sh"
if [ -n "${BOOTSCREEN_KERNEL:-}" ]; then
	scp $opts "$results/kernel-under-test" "root@$address:/boot/kernel/.kernel.new"
	guest 'set -e; if [ ! -f /boot/kernel/kernel.stock ]; then cp -p /boot/kernel/kernel /boot/kernel/kernel.stock; fi; mv -f /boot/kernel/.kernel.new /boot/kernel/kernel'
fi
scp $opts "$loader/build/boot/loader.efi" "root@$address:/tmp/loader.efi"
guest 'set -e; mount_msdosfs /dev/vtbd0p1 /mnt; cp /tmp/loader.efi /mnt/EFI/BOOT/BOOTX64.EFI.new; mv -f /mnt/EFI/BOOT/BOOTX64.EFI.new /mnt/EFI/BOOT/BOOTX64.EFI; umount /mnt'
guest 'rm -rf /boot/lua/kaiseki /boot/images/kaiseki'
tar -C "$loader/build" -cf - boot | guest 'tar -C / -xf -'
guest 'cat >/etc/rc.d/bootscreen_test_hold' <<'EOF'
#!/bin/sh
# PROVIDE: bootscreen_test_hold
# REQUIRE: bootscreen
# BEFORE: netif
. /etc/rc.subr
name=bootscreen_test_hold
start_cmd=bootscreen_test_hold_start
bootscreen_test_hold_start() { sleep 120; }
run_rc_command "$1"
EOF
guest 'chmod 555 /etc/rc.d/bootscreen_test_hold && printf "%s\n" "efi_force_graphics=\"YES\"" "exec=\"efi-autoresizecons\"" "kaiseki_menu_delay=\"120\"" "kaiseki_gop=\"force\"" "bootscreen_debug=\"YES\"" >/boot/loader.conf.d/bootscreen-test.conf'
guest "printf '%s\n' 'kaiseki_c_rows=\"${BOOTSCREEN_C_ROWS:-YES}\"' >>/boot/loader.conf.d/bootscreen-test.conf"
guest "printf '%s\n' 'kaiseki_c_regions=\"${BOOTSCREEN_C_REGIONS:-${BOOTSCREEN_C_ROWS:-YES}}\"' >>/boot/loader.conf.d/bootscreen-test.conf"
guest "printf '%s\n' 'kaiseki_profile=\"${BOOTSCREEN_PROFILE:-NO}\"' >>/boot/loader.conf.d/bootscreen-test.conf"
guest 'bectl create mockup-recovery >/dev/null 2>&1 || true'
stop_vm

echo "loader frame: same pixels as the generated bootscreen reference"
run_vm
wait_frame loader "$results/loader-initial.png"

echo "administration menu: mockup views, navigation and quiet-screen return"
menu_key space
menu_capture main "Boot the selected system"
menu_key down
menu_capture main-kernel "Choose a kernel for this boot"
menu_key up
menu_capture main-warm-up "Boot the selected system"
menu_key down
menu_capture main-kernel-warm "Choose a kernel for this boot"
menu_key down
menu_capture main-boot-environments "Select a ZFS boot environment"
menu_key enter
menu_capture boot-environments "efidrmtest/ROOT/default"
menu_key esc
menu_key down
menu_capture main-options "Choose startup and debugging options"
menu_key enter
menu_capture options "Back"
menu_key esc
menu_key down
menu_key down
menu_capture main-recovery "Inspect and recover the loader"
menu_key enter
menu_capture recovery "Load system defaults"
menu_key esc
menu_key down
menu_capture main-power "Leave the machine unchanged"
menu_key enter
menu_capture power "Restart the machine"
menu_key esc
menu_key esc
menu_capture quiet-return quiet

if [ "${BOOTSCREEN_PROFILE:-NO}" = YES ]; then
	echo "continue boot: preserve navigation profiles through early rc"
	menu_key enter
else
	stop_vm
	echo "continue boot: first menu action reaches early rc"
	run_vm
	wait_frame loader "$results/loader-initial.png"
	menu_key space
	menu_key enter
fi

echo "early-rc frame: same geometry, disk and system lit by real metadata"
wait_frame early "$results/loader-early-rc.png"
wait_ssh
wait_handoff

if [ -n "${BOOTSCREEN_KERNEL:-}" ]; then
	guest 'set -eu; [ "$(sysctl -n kern.ident)" = PIWM ]; [ -s /boot/kernel/kernel.stock ]; [ ! -e /dev/consolectl ]; printf "kernel: %s\n" "$(sysctl -n kern.ident)"'
fi

guest 'kenv bootscreen.loader_state 2>/dev/null || true; set -eu; ! kenv kaiseki_menu_error >/dev/null 2>&1; release=$(kenv bootscreen.release); be=$(kenv bootscreen.be); disk=$(kenv bootscreen.disk); gop=$(kenv bootscreen.gop); [ "$(kenv boot_mutemsgs)" = YES ]; [ "$(kenv boot_mute)" != YES ]; [ "$(kenv hw.syscons.disable)" = 1 ]; test ! -e /dev/ttyv0; ! pgrep -x seatd >/dev/null 2>&1; ! kenv splash >/dev/null 2>&1; [ "$release" = "$(freebsd-version)" ]; [ "$gop" = 1920x1080x32 ]; [ "$disk" = "${be%%/*}" ]; grep -F "loader display: $gop" /var/run/bootscreen/events.log; grep -F "the boot disk: $disk" /var/run/bootscreen/events.log; grep -F "system: $be" /var/run/bootscreen/events.log; grep -F "starting services · $release" /var/run/bootscreen/events.log; printf "kenv: release=%s be=%s disk=%s gop=%s\n" "$release" "$be" "$disk" "$gop"'
if [ "${BOOTSCREEN_PROFILE:-NO}" = YES ]; then
	guest 'set -e; printf "tsc_hz=%s\n" "$(sysctl -n machdep.tsc_freq)"; kenv kaiseki_profile; kenv kaiseki_profile_state; kenv kaiseki_profile_latest' >"$results/menu-profile.log"
	cat "$results/menu-profile.log"
fi
python3 "$root/tools/vnc-capture.py" "$results/loader-handoff.png"

guest 'rm -f /etc/rc.d/bootscreen_test_hold /boot/loader.conf.d/bootscreen-test.conf'
stop_vm

echo "PASS: loader pixels, administration menu, metadata hand-off, early-rc frame and piwm hand-off"
