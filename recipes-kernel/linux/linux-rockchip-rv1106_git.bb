# Rockchip's vendor kernel, develop-6.12, with our own board device tree on Rockchip's rv1106.dtsi. The base config is
# Rockchip's minimal fast-boot rv1106_defconfig + rv1106-evb.config (adds MMC and ext4); the fragments add the board's
# devices and what a systemd distro needs.
SUMMARY = "Rockchip vendor Linux 6.12 for the RV1106 (Luckfox Pico Pro Max)"
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://COPYING;md5=6bc538ed5bd9a7fc9398086aedcd7e46"

# Config fragments, merged in this order over rv1106_defconfig + rv1106-evb.config. A layer above adds its own with
# SRC_URI:append and RV1106_KERNEL_FRAGMENTS:append; every CONFIG_ line in every fragment must survive olddefconfig.
# rv1106-release.cfg unless LUCKFOX_KERNEL_DEBUG is 1 (conf/machine/luckfox-pico-max.conf).
RV1106_KERNEL_FRAGMENTS = "rv1106-platform.cfg rv1106-board.cfg rv1106-board-io.cfg \
                           ${@bb.utils.contains('DISTRO_FEATURES', 'systemd', 'rv1106-systemd.cfg', '', d)} \
                           ${@'' if d.getVar('LUCKFOX_KERNEL_DEBUG') == '1' else 'rv1106-release.cfg'} \
                           ${@'rv1106-fiq-debugger.cfg' if d.getVar('LUCKFOX_FIQ_DEBUGGER') == '1' else 'rv1106-console-8250.cfg'}"

SRC_URI = "git://github.com/rockchip-linux/kernel.git;protocol=https;branch=develop-6.12 \
           file://rv1106g-luckfox-pico-pro-max.dts \
           file://rv1106g-luckfox-pico-pro-max-fiq.dts \
           file://rv1106-fiq-debugger.cfg \
           file://rv1106-console-8250.cfg \
           file://rv1106-platform.cfg \
           file://rv1106-board.cfg \
           file://rv1106-board-io.cfg \
           file://rv1106-systemd.cfg \
           file://rv1106-release.cfg \
           file://0001-rknpu-build-for-32-bit-arm.patch \
           file://0002-rknpu-keep-a-reference-to-buffers-it-allocates.patch \
           file://0003-spinand-optional-busy-wait-status-polling.patch \
           file://0004-spi-rockchip-sfc-spin-on-dma-completion.patch \
           file://0005-seccomp-build-the-action-cache-before-taking-siglock.patch"
# Pinned 2026-12-17 (rockchip-linux/kernel develop-6.12); moved only on purpose, with the board checks re-run.
SRCREV = "470f9dccbdc42e7b8a824d0a5c5640a10e9457d2"
PV = "6.12+git"

COMPATIBLE_MACHINE = "rv1106"
inherit kernel
# kernel.bbclass sets S to the shared kernel-source dir and moves a recipe's own checkout there only if S names it.
S = "${UNPACKDIR}/${BP}"
KBUILD_DEFCONFIG = "rv1106_defconfig"
KERNEL_EXTRA_ARGS += "LOADADDR=0x00008000"
DEPENDS += "openssl-native util-linux-native"

# The NPU driver (rknpu 0.9.8 in this tree) is a module (kernel-module-rknpu), loaded at boot when installed.
KERNEL_MODULE_AUTOLOAD += "rknpu"

# Board device trees (file names without .dts, from SRC_URI) put beside rv1106.dtsi and into its Makefile. A layer
# above adds its own board file (one that includes this layer's, say) with SRC_URI:append, RV1106_BOARD_DTS:append and
# KERNEL_DEVICETREE:append.
RV1106_BOARD_DTS = "rv1106g-luckfox-pico-pro-max rv1106g-luckfox-pico-pro-max-fiq"

# The board file goes in beside Rockchip's rv1106.dtsi, and into the DTS Makefile. And the base config: plain
# kernel.bbclass ignores KBUILD_DEFCONFIG (only kernel-yocto.bbclass reads it) and falls back to multi_v7_defconfig,
# which has no CPU_RV1106, so the RV1106 clock and pinctrl drivers were missing and every clocked device deferred
# forever ("Waiting for root device", leds-gpio "Failed to get GPIO"). Copy it ourselves.
do_configure:prepend() {
    cp ${S}/arch/${ARCH}/configs/${KBUILD_DEFCONFIG} ${B}/.config
    for b in ${RV1106_BOARD_DTS}; do
        install -m 0644 ${UNPACKDIR}/$b.dts ${S}/arch/arm/boot/dts/rockchip/
        grep -q "$b.dtb" ${S}/arch/arm/boot/dts/rockchip/Makefile || \
            echo "dtb-\$(CONFIG_ARCH_ROCKCHIP) += $b.dtb" >> ${S}/arch/arm/boot/dts/rockchip/Makefile
    done
}

do_configure:append() {
    frags=""
    for f in ${RV1106_KERNEL_FRAGMENTS}; do frags="$frags ${UNPACKDIR}/$f"; done
    cd ${S}
    ./scripts/kconfig/merge_config.sh -m -O ${B} ${B}/.config arch/arm/configs/rv1106-evb.config $frags
    oe_runmake -C ${S} O=${B} olddefconfig
    # olddefconfig drops any symbol whose dependencies are off, without a word (it once lost dm-verity, under MD).
    # Every line of the fragments must survive into the final .config, or the build stops here.
    lost=""
    for l in $(grep -hE '^CONFIG_' $frags); do
        grep -qx "$l" ${B}/.config || lost="$lost $l"
    done
    for s in $(sed -n 's/^# \(CONFIG_[A-Za-z0-9_]*\) is not set$/\1/p' $frags); do
        grep -q "^$s=" ${B}/.config && lost="$lost $s(on)"
    done
    grep -q '^CONFIG_CPU_RV1106=y' ${B}/.config || lost="$lost CPU_RV1106(base config is not rv1106_defconfig)"
    [ -z "$lost" ] || bbfatal "kernel fragment options lost by olddefconfig:$lost"
}
do_configure[vardeps] += "RV1106_KERNEL_FRAGMENTS RV1106_BOARD_DTS"

FILES:${KERNEL_PACKAGE_NAME}-devicetree += "/${KERNEL_IMAGEDEST}/*.dtb"
