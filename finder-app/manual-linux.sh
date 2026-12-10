#!/bin/bash
# Script outline to install and build kernel.
# Author: Siddhant Jajoo.


set -euo pipefail

if [ "$#" -gt 1 ]; then
	echo "Usage: $0 [outdir]" >&2
	exit 1
fi

SCRIPT_DIR=$(cd -- "$(dirname -- "$0")" && pwd)
OUTDIR=${1:-/tmp/aeld}

if ! mkdir -p "$OUTDIR"; then
	echo "Unable to create output directory: $OUTDIR" >&2
	exit 1
fi
OUTDIR=$(cd -- "$OUTDIR" && pwd)

KERNEL_REPO=https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git
KERNEL_VERSION=v5.15.163
KERNEL_DIR="$OUTDIR/linux-stable"
BUSYBOX_VERSION=1_33_1
BUSYBOX_DIR="$OUTDIR/busybox"
ARCH=arm64
CROSS_COMPILE=aarch64-none-linux-gnu-
ROOTFS="$OUTDIR/rootfs"

if [ ! -d "$KERNEL_DIR/.git" ]; then
	echo "Cloning Linux $KERNEL_VERSION into $KERNEL_DIR"
	git clone --depth 1 --single-branch --branch "$KERNEL_VERSION" \
		"$KERNEL_REPO" "$KERNEL_DIR"
fi

if ! git -C "$KERNEL_DIR" rev-parse --verify "refs/tags/$KERNEL_VERSION" >/dev/null 2>&1; then
	git -C "$KERNEL_DIR" fetch --depth 1 origin \
		"refs/tags/$KERNEL_VERSION:refs/tags/$KERNEL_VERSION"
fi
git -C "$KERNEL_DIR" checkout --detach "$KERNEL_VERSION"

if [ ! -f "$KERNEL_DIR/arch/$ARCH/boot/Image" ]; then
	make -C "$KERNEL_DIR" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE" mrproper
	make -C "$KERNEL_DIR" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE" defconfig
	make -C "$KERNEL_DIR" -j"$(nproc)" ARCH="$ARCH" \
		CROSS_COMPILE="$CROSS_COMPILE" Image
fi
cp "$KERNEL_DIR/arch/$ARCH/boot/Image" "$OUTDIR/Image"

if [ -d "$ROOTFS" ]; then
	sudo rm -rf -- "$ROOTFS"
fi

# TODO: Create necessary base directories
mkdir -p "$ROOTFS"/{bin,dev,etc,home,lib,lib64,proc,sbin,sys,tmp,usr,var}
mkdir -p "$ROOTFS"/usr/{bin,lib,sbin} "$ROOTFS/var/log"

if [ ! -d "$BUSYBOX_DIR/.git" ]; then
	echo "Cloning BusyBox $BUSYBOX_VERSION into $BUSYBOX_DIR"
	git clone --depth 1 --single-branch --branch "$BUSYBOX_VERSION" \
		https://git.busybox.net/busybox/ "$BUSYBOX_DIR"
fi
git -C "$BUSYBOX_DIR" checkout --detach "$BUSYBOX_VERSION"

# TODO: Make and install busybox
make -C "$BUSYBOX_DIR" distclean
make -C "$BUSYBOX_DIR" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE" defconfig
make -C "$BUSYBOX_DIR" -j"$(nproc)" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE"
make -C "$BUSYBOX_DIR" CONFIG_PREFIX="$ROOTFS" ARCH="$ARCH" \
	CROSS_COMPILE="$CROSS_COMPILE" install

# TODO: Add library dependencies to rootfs
SYSROOT=$("${CROSS_COMPILE}gcc" --print-sysroot)
cp "$SYSROOT/lib/ld-linux-aarch64.so.1" "$ROOTFS/lib/"
cp "$SYSROOT/lib64/libm.so.6" "$ROOTFS/lib64/"
cp "$SYSROOT/lib64/libresolv.so.2" "$ROOTFS/lib64/"
cp "$SYSROOT/lib64/libc.so.6" "$ROOTFS/lib64/"

sudo mknod -m 666 "$ROOTFS/dev/null" c 1 3
sudo mknod -m 600 "$ROOTFS/dev/console" c 5 1

# TODO: Clean and build the writer utility
make -C "$SCRIPT_DIR" clean
make -C "$SCRIPT_DIR" CROSS_COMPILE="$CROSS_COMPILE"

# TODO: Copy the finder related scripts and executables to the target /home directory
# on the target rootfs
cp "$SCRIPT_DIR/../build/writer" "$ROOTFS/home/"
cp "$SCRIPT_DIR/finder.sh" "$SCRIPT_DIR/finder-test.sh" \
	"$SCRIPT_DIR/autorun-qemu.sh" "$ROOTFS/home/"
mkdir -p "$ROOTFS/home/conf"
cp "$SCRIPT_DIR/../conf/username.txt" "$SCRIPT_DIR/../conf/assignment.txt" \
	"$ROOTFS/home/conf/"

# TODO: Chown the root directory
sudo chown -R root:root "$ROOTFS"

# TODO: Create initramfs.cpio.gz
(cd "$ROOTFS" && find . -print0 | cpio --null -o -H newc --owner=0:0) \
	| gzip -c > "$OUTDIR/initramfs.cpio.gz"

echo "Built kernel and initramfs in $OUTDIR"
