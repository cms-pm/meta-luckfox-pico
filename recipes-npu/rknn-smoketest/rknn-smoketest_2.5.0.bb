# The NPU golden test for RV1106 boards: Rockchip's own mobilenet_v1 demo model and its two images, fetched from
# rknn-toolkit2 at the runtime's tag (never copied into this layer), classified on the NPU; `rknn-smoketest-run`
# checks the classes and prints PASS or FAIL.
SUMMARY = "RKNN NPU golden test (mobilenet_v1 dog and cat) for the RV1106"
LICENSE = "MIT & Rockchip-rknn"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302 \
                    file://LICENSE;md5=de9639f691adad4a331d323b41a41dba"
NO_GENERIC_LICENSE[Rockchip-rknn] = "LICENSE"
LICENSE_FLAGS = "rockchip-rknn"

SRC_URI = "git://github.com/airockchip/rknn-toolkit2.git;protocol=https;branch=master \
           file://rknn-smoketest.c file://rknn-smoketest-run"
# The v2.5.0 tag's commit, as rknn-runtime.
SRCREV = "2c723177a94fac65cbc036d722907ddbc91980cf"

COMPATIBLE_MACHINE = "rv1106"
DEPENDS = "rknn-runtime"
RDEPENDS:${PN} = "rknn-runtime"

DEMO = "${S}/rknpu2/examples/RV1106_RV1103/rknn_mobilenet_demo"

# Compiled from inside ${B}, which OE's debug prefix map covers (a source in UNPACKDIR outside S leaves the build path in
# the debug info: QA buildpaths).
do_compile() {
    cp ${UNPACKDIR}/rknn-smoketest.c ${B}/
    ${CC} ${CFLAGS} ${LDFLAGS} -std=gnu11 -Wall -Wno-unused-function \
        -I${STAGING_INCDIR}/rknn -I${S}/rknpu2/examples/3rdparty \
        -o ${B}/rknn-smoketest ${B}/rknn-smoketest.c -lrknnmrt -lm
}

do_install() {
    install -D -m 0755 ${B}/rknn-smoketest ${D}${bindir}/rknn-smoketest
    install -m 0755 ${UNPACKDIR}/rknn-smoketest-run ${D}${bindir}/rknn-smoketest-run
    install -d ${D}${datadir}/rknn-smoketest
    install -m 0644 ${DEMO}/model/RV1106_RV1103/mobilenet_v1.rknn ${DEMO}/model/dog_224x224.jpg ${DEMO}/model/cat_224x224.jpg \
        ${D}${datadir}/rknn-smoketest/
}
FILES:${PN} += "${datadir}/rknn-smoketest"
