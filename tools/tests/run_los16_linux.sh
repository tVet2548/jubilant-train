#!/usr/bin/env bash
# Run the APK's ARM64 guest binaries in a disposable Linux VM without KVM.
set -euo pipefail
apk=$(realpath "${1:?ARM64 APK}")
rom=$(realpath "${2:?verified ext4 LOS16 test image}")
out=$(realpath -m "${3:?report directory}")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work"/{disk/native,disk/HyperVM/vms/vm_0123abcd,initramfs/{bin,system/bin,proc,sys,dev,data,modules,tmp}}
native=app/src/main/cpp
gcc -std=c11 -c "$native/seccomp_policy.c" -o "$work/policy.o"
g++ -O2 -std=c++17 -static -pthread -I "$native" -I tools/tests/include \
    tools/tests/los16_linux_driver.cpp "$native"/{vm_engine,graphics_bridge,input_bridge}.cpp \
    "$work/policy.o" -lz -o "$work/disk/driver"
unzip -jq "$apk" 'lib/arm64-v8a/*.so' -d "$work/disk/native"
chmod 755 "$work/disk/native/"*.so

base=https://deb.debian.org/debian/pool/main
curl -fsSL --retry 3 "$base/l/linux/linux-image-6.1.0-50-cloud-arm64-unsigned_6.1.176-1_arm64.deb" -o "$work/kernel.deb"
curl -fsSL --retry 3 "$base/b/busybox/busybox-static_1.35.0-4+deb12u1+b1_arm64.deb" -o "$work/busybox.deb"
dpkg-deb -x "$work/kernel.deb" "$work/kernel"
dpkg-deb -x "$work/busybox.deb" "$work/busybox"
cp "$work/busybox/bin/busybox" "$work/initramfs/busybox"
for cmd in sh mkdir mount umount sleep insmod chmod date env head sed tr touch cat sync poweroff tail; do
    ln -s /busybox "$work/initramfs/bin/$cmd"
done
ln -s /busybox "$work/initramfs/system/bin/sh"
for mod in virtio virtio_ring virtio_mmio virtio_blk; do
    find "$work/kernel/lib/modules" -name "$mod.ko" -exec cp '{}' "$work/initramfs/modules/" ';'
done
cat > "$work/initramfs/init" <<'INIT'
#!/bin/sh
set -e
export PATH=/bin
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev
chmod 1777 /tmp
for name in virtio virtio_ring virtio_mmio virtio_blk; do insmod /modules/$name.ko; done
for i in 1 2 3 4 5; do
    if [ -b /dev/vda ] && [ -b /dev/vdb ]; then break; fi
    sleep 1
done
mount -t ext4 -o nosuid,nodev /dev/vda /data
rom=/dev/vdb
if [ ! -f /data/driver ]; then
    umount /data
    mount -t ext4 -o nosuid,nodev /dev/vdb /data
    rom=/dev/vda
fi
root=/data/HyperVM/vms/vm_0123abcd
mount -t ext4 -o nosuid,nodev "$rom" "$root"
/busybox chown -Rh 1000:1000 "$root"
/busybox chown -R 1000:1000 /data/native
/busybox chown 1000:1000 /data
# The APK's unprivileged PRoot executable uses the Android dynamic linker.
/busybox cp "$root/system/bin/linker64" /system/bin/linker64
mkdir /system/lib64
for lib in libc libm libdl; do /busybox cp "$root/system/lib64/$lib.so" /system/lib64/; done
rc=0
/data/driver || rc=$?
echo "HYPERVM_LINUX_HARNESS_EXIT=$rc"
sync
umount "$root"
umount /data
poweroff -f
INIT
chmod 755 "$work/initramfs/init"
( cd "$work/initramfs" && find . -print0 | cpio -o -0 -H newc | gzip -1 ) > "$work/initrd.gz"
mkfs.ext4 -q -F -d "$work/disk" "$work/data.img" 256M
rc=0
timeout 530 qemu-system-aarch64 -machine virt -accel tcg -cpu cortex-a72 -smp 4 -m 3072 \
    -kernel "$work"/kernel/boot/vmlinuz-* -initrd "$work/initrd.gz" \
    -append 'console=ttyAMA0 quiet panic=1' -nographic -no-reboot -net none \
    -drive "file=$work/data.img,format=raw,if=none,id=d1" -device virtio-blk-device,drive=d1 \
    -drive "file=$rom,format=raw,if=none,snapshot=on,id=d2" -device virtio-blk-device,drive=d2 \
    > "$out/los16-boot.log" 2>&1 || rc=$?
tail -60 "$out/los16-boot.log"
for shot in first-frame after-boot; do
    debugfs -R "dump /$shot.png $out/$shot.png" "$work/data.img" 2>/dev/null || true
done
test "$rc" -eq 0
grep -q '^HYPERVM_LINUX_HARNESS_EXIT=0' "$out/los16-boot.log"
test -s "$out/after-boot.png"
