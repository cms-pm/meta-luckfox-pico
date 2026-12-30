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
# The DDR init blob's console: empty keeps Rockchip's (UART2, mux m1, 115200, the stock board). "ID IOMUX BAUD", for
# example "4 1 115200" for UART4 m1, rewrites it with rkbin's own ddrbin_tool.py. SPL and U-Boot follow the blob: it
# muxes the pins and passes the port on (the serial ATAG), so set U-Boot's CONFIG_DEBUG_UART_BASE to match, and the
# kernel's console. The version text is kept, so the result is the same on every build.
RV1106_DDRBIN_UART ??= ""
inherit python3native
DEPENDS = "${@'python3-native' if d.getVar('RV1106_DDRBIN_UART') else ''}"
PACKAGES = ""

do_configure[noexec] = "1"
do_compile[noexec] = "1"

# The non-1500000Baud DDR build, so the DDR/SPL banner is at 115200, as the console.
do_deploy() {
    install -d ${DEPLOYDIR}/rkbin
    # RKTRUST: make.sh packs uboot.img with RKTRUST/RV1106TOS.ini (OP-TEE), beside RKBOOT's loader ini.
    cp -a ${S}/bin ${S}/RKBOOT ${S}/RKTRUST ${S}/tools ${S}/LICENSE ${DEPLOYDIR}/rkbin/
    if [ -n "${RV1106_DDRBIN_UART}" ]; then
        set -- ${RV1106_DDRBIN_UART}
        [ $# -eq 3 ] || bbfatal "RV1106_DDRBIN_UART wants ID IOMUX BAUD, got '${RV1106_DDRBIN_UART}'"
        # The DDR blob the SD loader packs (make.sh: RKBOOT/RV1106MINIALL.ini, FlashData).
        ddr=${DEPLOYDIR}/rkbin/$(sed -n 's/^FlashData=//p' ${S}/RKBOOT/RV1106MINIALL.ini | tr -d '\r')
        [ -f "$ddr" ] || bbfatal "no DDR blob $ddr"
        sed -e "s/^uart id=$/uart id=$1/" -e "s/^uart iomux=$/uart iomux=$2/" -e "s/^uart baudrate=$/uart baudrate=$3/" \
            ${S}/tools/ddrbin_param.txt > ${WORKDIR}/ddrbin_param.txt
        ${PYTHON} ${S}/tools/ddrbin_tool.py rv1106 ${WORKDIR}/ddrbin_param.txt "$ddr" --ver_edit=" "
        ${PYTHON} ${S}/tools/ddrbin_tool.py rv1106 -g ${WORKDIR}/ddrbin_gen.txt "$ddr"
        grep -qx "uart id=$1" ${WORKDIR}/ddrbin_gen.txt && grep -qx "uart iomux=$2" ${WORKDIR}/ddrbin_gen.txt || \
            bbfatal "the DDR blob's console did not change to UART$1 m$2"
    fi
}
do_deploy[vardeps] += "RV1106_DDRBIN_UART"
addtask deploy after do_install before do_build
do_install[noexec] = "1"
