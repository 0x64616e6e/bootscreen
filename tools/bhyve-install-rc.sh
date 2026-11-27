#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
work=/tmp/efidrm-bhyve
address=192.168.56.2
opts="-o BatchMode=yes -o ConnectTimeout=2 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$work/known_hosts"

for file in bootscreen bootscreen_network bootscreen_display; do
	scp $opts "$root/rc/$file" "root@$address:/etc/rc.d/$file"
done
scp $opts "$root/rc/local.rc.subr" "root@$address:/etc/local.rc.subr"
ssh $opts "root@$address" 'sed -i "" "/^bootscreen\./d" /boot/loader.conf'
scp $opts /usr/local/sbin/greetd "root@$address:/usr/local/sbin/.greetd.new"
ssh $opts "root@$address" 'mv -f /usr/local/sbin/.greetd.new /usr/local/sbin/greetd'
scp $opts /usr/local/etc/rc.d/greetd "root@$address:/etc/rc.d/greetd"
ssh $opts "root@$address" 'chmod 555 /etc/rc.d/greetd'
ssh $opts "root@$address" 'mkdir -p /usr/local/etc/greetd && pw groupadd _greetd -g 324 2>/dev/null || true; pw useradd _greetd -u 324 -g _greetd -d /var/empty -s /usr/sbin/nologin 2>/dev/null || true; pw groupmod video -m _greetd'
scp $opts /usr/local/etc/greetd/config.toml "root@$address:/usr/local/etc/greetd/config.toml"
scp $opts /etc/devfs.conf "root@$address:/etc/devfs.conf"
scp $opts /etc/pam.d/greetd "root@$address:/etc/pam.d/greetd"
ssh $opts "root@$address" 'rm -f /var/run/xdg/_greetd/xdg_session.*'
ssh $opts "root@$address" 'rm -f /var/log/bootscreen-trace.log && chmod 555 /etc/rc.d/bootscreen /etc/rc.d/bootscreen_network /etc/rc.d/bootscreen_display && sysrc bootscreen_enable=YES seatd_enable=NO greetd_enable=YES'
