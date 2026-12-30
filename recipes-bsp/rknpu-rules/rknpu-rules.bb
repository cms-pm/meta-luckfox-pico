SUMMARY = "The npu group, and /dev/rknpu for it (RV1106)"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"
SRC_URI = "file://60-rknpu.rules"
S = "${UNPACKDIR}"
PACKAGE_ARCH = "${MACHINE_ARCH}"
COMPATIBLE_MACHINE = "rv1106"

inherit useradd
USERADD_PACKAGES = "${PN}"
GROUPADD_PARAM:${PN} = "--system npu"

do_install() {
    install -d ${D}${nonarch_base_libdir}/udev/rules.d
    install -m 0644 ${S}/60-rknpu.rules ${D}${nonarch_base_libdir}/udev/rules.d/
}
FILES:${PN} = "${nonarch_base_libdir}/udev/rules.d"
