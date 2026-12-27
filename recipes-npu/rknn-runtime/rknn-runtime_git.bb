# Rockchip's RKNN mini runtime for the RV1106 (librknnmrt.so) and its headers. The RKNN SDK licence's wording on
# redistributing the unmodified binary is ambiguous; read it before shipping images. The LICENSE ships with the package.
# The glibc build is rknpu2/runtime/Linux/librknn_api/armhf/; the armhf-uclibc one is what Luckfox's own image uses (uclibc),
# which this Yocto image (glibc) must NOT use.
SUMMARY = "Rockchip RKNN mini runtime (librknnmrt) for RV1106"
LICENSE = "Rockchip-rknn"
LIC_FILES_CHKSUM = "file://LICENSE;md5=de9639f691adad4a331d323b41a41dba"
NO_GENERIC_LICENSE[Rockchip-rknn] = "LICENSE"

SRC_URI = "git://github.com/airockchip/rknn-toolkit2.git;protocol=https;branch=master"
# The v2.5.0 tag's commit (2026-10-13): librknnmrt 2.5.0 (74ea630ce8, 2026-09-30), the first glibc armhf build Rockchip
# publishes. Matched set: kernel rknpu 0.9.8, this runtime, models converted with rknn-toolkit2 2.5.0.
SRCREV = "2c723177a94fac65cbc036d722907ddbc91980cf"
PV = "2.5.0"

COMPATIBLE_MACHINE = "rv1106"
# The RKNN SDK licence does not clearly allow redistributing the unmodified runtime: users accept it explicitly with
# LICENSE_FLAGS_ACCEPTED += "rockchip-rknn". The recipe fetches it from Rockchip at build time; this layer ships no copy.
LICENSE_FLAGS = "rockchip-rknn"
INSANE_SKIP:${PN} += "already-stripped ldflags"
# A prebuilt library without a soname-versioned name: ship it as-is.
SOLIBS = ".so"
FILES_SOLIBSDEV = ""
FILES:${PN} = "${libdir}/librknnmrt.so ${datadir}/licenses/${PN}/LICENSE"

do_configure[noexec] = "1"
do_compile[noexec] = "1"

do_install() {
    install -d ${D}${libdir} ${D}${includedir}/rknn ${D}${datadir}/licenses/${PN}
    install -m 0755 ${S}/rknpu2/runtime/Linux/librknn_api/armhf/librknnmrt.so ${D}${libdir}/librknnmrt.so
    install -m 0644 ${S}/rknpu2/runtime/Linux/librknn_api/include/*.h ${D}${includedir}/rknn/
    install -m 0644 ${S}/LICENSE ${D}${datadir}/licenses/${PN}/LICENSE
}
