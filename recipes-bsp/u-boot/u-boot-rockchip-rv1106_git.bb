# Rockchip's vendor U-Boot (2017.09, next-dev) for the RV1106, as Rockchip's SDK builds it: `make rv1106_defconfig`, then
# `./make.sh --spl-new`, which needs the rkbin tree at ../rkbin and writes the idblock (DDR init + SPL) and the FIT
# uboot.img (U-Boot + OP-TEE). Deploys idblock.img and uboot.img for the wks.
SUMMARY = "Rockchip vendor U-Boot (2017.09) for the RV1106"
LICENSE = "GPL-2.0-or-later"
LIC_FILES_CHKSUM = "file://Licenses/gpl-2.0.txt;md5=b234ee4d69f5fce4486a80fdaf4a4263"

SRC_URI = "git://github.com/rockchip-linux/u-boot.git;protocol=https;branch=next-dev \
           file://rv1106-board.cfg \
           file://rv1106-release.cfg \
           file://0001-evb-rv1106-take-the-boot-command-from-board-bootcmd.h.patch"
# Pinned 2026-12-17 (rockchip-linux/u-boot next-dev); moved only on purpose.
SRCREV = "1c535d65b8509f388d09e49fb6961f49fda35a1d"
PV = "2017.09+git"

COMPATIBLE_MACHINE = "rv1106"
# The machine names this recipe as its bootloader; wic waits on it (WKS_FILE_DEPENDS).
PROVIDES += "virtual/bootloader"
DEPENDS = "rkbin-rv1106 xz-native u-boot-mkimage-native dtc-native swig-native python3-native python3-pyelftools-native openssl-native bc-native"

inherit deploy
B = "${S}"
# fw_env.config describes this machine's card layout.
PACKAGE_ARCH = "${MACHINE_ARCH}"

# U-Boot config fragments merged over rv1106_defconfig; a layer above adds its own with SRC_URI:append and
# RV1106_UBOOT_FRAGMENTS:append. Every line must survive olddefconfig. rv1106-release.cfg unless
# LUCKFOX_UBOOT_INTERRUPT is 1 (conf/machine/luckfox-pico-max.conf).
RV1106_UBOOT_FRAGMENTS = "rv1106-board.cfg ${@'' if d.getVar('LUCKFOX_UBOOT_INTERRUPT') == '1' else 'rv1106-release.cfg'}"

# The boot command (2017.09 takes it from a header, not Kconfig). The default boots the luckfox-pico-sd.wks.in layout:
# the kernel and the device tree from /boot on the root partition (GPT label "rootfs", partition 5) of the TF card,
# which is mmc 1 in this tree (mmc 0 is the absent eMMC). Load addresses: the vendor layout puts the zImage at 0x808000
# and assumes it is under 4 MiB; these sit above the decompressed kernel and below OP-TEE at 0x03d00000 (rkbin
# RKTRUST/RV1106TOS.ini). No double quotes: it becomes a C string.
RV1106_ROOT_PART_NUM ?= "5"
RV1106_BOOTARGS ?= "root=PARTLABEL=rootfs rootwait=30 rw rootfstype=ext4 panic=10 coherent_pool=0 rk_dma_heap_cma=48M \
earlycon=uart8250,mmio32,0xff4c0000 console=${LUCKFOX_CONSOLE_TTY}${@'' if d.getVar('LUCKFOX_FIQ_DEBUGGER') == '1' else ',115200n8'}"
RV1106_UBOOT_BOOTCMD_MARKER ?= "luckfox-pico: nothing could boot"
RV1106_UBOOT_BOOTCMD ?= "setenv fdt_addr_r 0x01f00000; setenv kernel_addr_r 0x02000000; \
if mmc dev 1 && load mmc 1:${RV1106_ROOT_PART_NUM} ${kernel_addr_r} /boot/zImage && \
load mmc 1:${RV1106_ROOT_PART_NUM} ${fdt_addr_r} /boot/${@os.path.basename(d.getVar('KERNEL_DEVICETREE').split()[0])}; then \
setenv bootargs ${RV1106_BOOTARGS}; bootz ${kernel_addr_r} - ${fdt_addr_r}; fi; \
echo ${RV1106_UBOOT_BOOTCMD_MARKER}; sleep 5; reset"

# make.sh looks for the blobs at ../rkbin, and packs the loader inside that tree: a private copy, not a link into the
# deploy dir (which is rkbin's shared output). It is read from rkbin's deploy, so wait for that, not just the sysroot.
do_configure[depends] += "rkbin-rv1106:do_deploy"
# The Makefile's HOSTCC defaults to `cc`, which Yocto's host-tools dir lacks; name the build compiler on the make command
# line (the Makefile assigns HOSTCC itself, so the environment would not win). make.sh takes no make variables, so
# do_compile puts a `cc` on PATH instead. Only `cc`: a shim named gcc would exec itself (BUILD_CC is gcc), forever.
EXTRA_OEMAKE = "HOSTCC='${BUILD_CC}' HOSTCXX='${BUILD_CXX}' HOSTLD='${BUILD_LD}'"
do_configure() {
    rm -rf ${S}/../rkbin
    cp -a ${DEPLOY_DIR_IMAGE}/rkbin ${S}/../rkbin
    # make.sh runs make with one job per host CPU; hold it to bitbake's PARALLEL_MAKE.
    sed -i 's/^JOB=.*/JOB=${@oe.utils.parallel_make(d) or 1}/' ${S}/make.sh
    oe_runmake -C ${S} rv1106_defconfig
    frags=""
    for f in ${RV1106_UBOOT_FRAGMENTS}; do frags="$frags ${UNPACKDIR}/$f"; done
    ${S}/scripts/kconfig/merge_config.sh -m -O ${S} ${S}/.config $frags
    oe_runmake -C ${S} olddefconfig
    # As the kernel recipe: olddefconfig silently drops what this tree doesn't have (it dropped USE_BOOTCOMMAND once).
    # Each option is checked at its last setting: a later fragment (a layer above) may override an earlier one.
    eff=$(awk '/^CONFIG_[A-Za-z0-9_]*=/ {k=$0; sub(/=.*/, "", k); v[k]=$0; if (!(k in o)) {o[k]=n++}}
               /^# CONFIG_[A-Za-z0-9_]* is not set$/ {k=$2; v[k]="off " k; if (!(k in o)) {o[k]=n++}}
               END {for (k in v) print v[k]}' $frags)
    lost=""
    for l in $(printf '%s\n' "$eff" | grep -E '^CONFIG_'); do
        grep -qx "$l" ${S}/.config || lost="$lost $l"
    done
    for o in $(printf '%s\n' "$eff" | sed -n 's/^off //p'); do
        grep -q "^$o=" ${S}/.config && lost="$lost $o(on)"
    done
    [ -z "$lost" ] || bbfatal "U-Boot fragment options lost by olddefconfig:$lost"
    # Included at the end of evb_rv1106.h, U-Boot proper only. The environment: evb_rv1106.h puts it on mmc 0, the
    # absent eMMC; the TF card is mmc 1. Two copies in the wks's uboot_env partition (rv1106-board.cfg's ENV_OFFSET and
    # ENV_SIZE; the second copy's offset is a header macro outside ENVF). Once an env is saved it carries bootcmd, so a
    # later change to the boot command applies only after `env default -a; env save`.
    cat > ${S}/include/configs/board-bootcmd.h <<'EOF'
#undef CONFIG_BOOTCOMMAND
#define CONFIG_BOOTCOMMAND "${RV1106_UBOOT_BOOTCMD}"
#undef CONFIG_SYS_MMC_ENV_DEV
#define CONFIG_SYS_MMC_ENV_DEV 1
#define CONFIG_SYS_REDUNDAND_ENVIRONMENT
#define CONFIG_ENV_OFFSET_REDUND 0x490000
EOF
}
do_configure[vardeps] += "RV1106_UBOOT_BOOTCMD RV1106_UBOOT_FRAGMENTS"

do_compile() {
    cd ${S}
    # Start clean: WORKDIR survives between builds, and a stale shim named gcc on this PATH would loop.
    rm -rf ${WORKDIR}/hostcc
    install -d ${WORKDIR}/hostcc
    printf '#!/bin/sh\nexec ${BUILD_CC} "$@"\n' > ${WORKDIR}/hostcc/cc
    chmod +x ${WORKDIR}/hostcc/cc
    # 2017.09 meets GCC 15: C23 by default (bool/true/false keywords) and new warnings under the Makefile's -Werror
    # (maybe-uninitialized in Rockchip pinctrl, enum-int-mismatch in cmd_process). KCFLAGS lands after -Werror.
    # gnu11 is what later U-Boot pins; the warnings stay visible in the log.
    PATH=${WORKDIR}/hostcc:$PATH KCFLAGS="-std=gnu11 -Wno-error" ./make.sh --spl-new CROSS_COMPILE=${TARGET_PREFIX}
    grep -qaF '${RV1106_UBOOT_BOOTCMD_MARKER}' ${S}/u-boot.bin || bbfatal "u-boot.bin lacks the board boot command"
    # SPL must load OP-TEE with U-Boot: it is the PSCI provider (without it the kernel oopses on its first smc).
    grep -q 'optee' ${S}/fit/u-boot.its || bbfatal "uboot.img has no optee node (CONFIG_SPL_OPTEE)"
}

# fw_printenv/fw_setenv must see the env where this U-Boot keeps it: the two copies in uboot_env, offsets relative to
# the partition.
do_install() {
    install -d ${D}${sysconfdir}
    printf '/dev/disk/by-partlabel/uboot_env 0x0000 0x8000\n/dev/disk/by-partlabel/uboot_env 0x8000 0x8000\n' > ${D}${sysconfdir}/fw_env.config
}
PACKAGES = "${PN}-env"
FILES:${PN}-env = "${sysconfdir}/fw_env.config"
CONFFILES:${PN}-env = "${sysconfdir}/fw_env.config"

do_deploy() {
    install -m 0644 ${S}/uboot.img ${DEPLOYDIR}/uboot.img
    install -m 0644 $(ls ${S}/*_idblock_v*.img | head -n 1) ${DEPLOYDIR}/idblock.img
    install -m 0644 ${S}/.config ${DEPLOYDIR}/u-boot-${MACHINE}.config
}
addtask deploy after do_compile before do_build
