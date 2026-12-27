# Rockchip's boot blobs for the RV1106 (DDR init, SPL, USB plug) and the tools that pack them. Their licence allows
# use, copying and distribution, forbids reverse engineering, and asks that the notices are kept: the LICENSE file is
# deployed with the blobs.
SUMMARY = "Rockchip RV1106 boot blobs and packing tools (rkbin)"
LICENSE = "Rockchip-rkbin"
LIC_FILES_CHKSUM = "file://LICENSE;md5=e1d83c54b4e0b5e550769dd04f092f6c"
NO_GENERIC_LICENSE[Rockchip-rkbin] = "LICENSE"

SRC_URI = "git://github.com/rockchip-linux/rkbin.git;protocol=https;branch=master"
# Pinned 2026-12-17; moved only on purpose.
SRCREV = "3e288fe814e059dd06833495f845cab04ac20a5c"
PV = "1.16+git"

# U-Boot's make.sh expects this tree at ../rkbin beside the U-Boot source, so the recipe stages it for u-boot-rockchip-rv1106.
inherit deploy
COMPATIBLE_MACHINE = "rv1106"
INHIBIT_DEFAULT_DEPS = "1"
PACKAGES = ""

do_configure[noexec] = "1"
do_compile[noexec] = "1"

# The non-1500000Baud DDR build, so the DDR/SPL banner is at 115200, as the console.
do_deploy() {
    install -d ${DEPLOYDIR}/rkbin
    # RKTRUST: make.sh packs uboot.img with RKTRUST/RV1106TOS.ini (OP-TEE), beside RKBOOT's loader ini.
    cp -a ${S}/bin ${S}/RKBOOT ${S}/RKTRUST ${S}/tools ${S}/LICENSE ${DEPLOYDIR}/rkbin/
}
addtask deploy after do_install before do_build
do_install[noexec] = "1"
