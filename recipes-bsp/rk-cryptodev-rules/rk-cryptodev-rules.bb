SUMMARY = "Root-only permissions for Rockchip's /dev/crypto (RV1106)"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"
SRC_URI = "file://60-rk-cryptodev.rules"
S = "${UNPACKDIR}"
PACKAGE_ARCH = "${MACHINE_ARCH}"
COMPATIBLE_MACHINE = "rv1106"

do_install() {
    install -d ${D}${nonarch_base_libdir}/udev/rules.d
    install -m 0644 ${S}/60-rk-cryptodev.rules ${D}${nonarch_base_libdir}/udev/rules.d/
}
FILES:${PN} = "${nonarch_base_libdir}/udev/rules.d"
