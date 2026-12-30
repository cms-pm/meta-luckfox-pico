# Live keyword spotting on the header mic. The detector is C (kws-detector.c); the model runs on the NPU on rv1106
# machines (PACKAGECONFIG rknn) and in float C elsewhere (any machine, for tests from files), with the same
# front end and rule either way. Model provenance and licence: files/MODEL-NOTICE (CC BY 4.0, from Speech Commands).
SUMMARY = "Keyword spotting on the header microphone (Speech Commands keywords, NPU or CPU)"
LICENSE = "MIT & CC-BY-4.0"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302 \
                    file://${COMMON_LICENSE_DIR}/CC-BY-4.0;md5=9b33bbd06fb58995fb0e299cd38d1838"

SRC_URI = "file://kws-detector.c file://Makefile file://kws-detector.service.in file://MODEL-NOTICE \
           file://kws-vt2.rknn file://kws-vt2.ref file://window.f32 file://melfb.f32"
S = "${UNPACKDIR}"

inherit systemd useradd
SYSTEMD_SERVICE:${PN} = "kws-detector.service"
# Its own system user (not root): in the audio group for the mic and, with the NPU backend, the npu group for
# /dev/rknpu (rknpu-rules). Clients of the event socket join the kws group.
USERADD_PACKAGES = "${PN}"
GROUPADD_PARAM:${PN} = "--system kws"
KWS_GROUPS = "audio${@',npu' if bb.utils.contains('PACKAGECONFIG', 'rknn', True, False, d) else ''}"
USERADD_PARAM:${PN} = "--system --gid kws --groups ${KWS_GROUPS} --no-create-home --home-dir /nonexistent --shell /sbin/nologin kws"

# The rknn backend is chosen by machine (rv1106), so the package is machine-specific.
PACKAGE_ARCH = "${MACHINE_ARCH}"
PACKAGECONFIG ??= "alsa"
PACKAGECONFIG:append:rv1106 = " rknn"
PACKAGECONFIG[rknn] = ",,rknn-runtime rknpu-rules,rknn-runtime rknpu-rules"
PACKAGECONFIG[alsa] = ",,alsa-lib,"
# The npu group must exist when the kws user is added.
USERADD_DEPENDS = "${@bb.utils.contains('PACKAGECONFIG', 'rknn', 'rknpu-rules', '', d)}"
KWS_BACKEND = "${@bb.utils.contains('PACKAGECONFIG', 'rknn', 'rknn', 'ref', d)}"
KWS_MODEL = "${@bb.utils.contains('PACKAGECONFIG', 'rknn', 'kws-vt2.rknn', 'kws-vt2.ref', d)}"

EXTRA_OEMAKE = "RKNN=${@bb.utils.contains('PACKAGECONFIG', 'rknn', '1', '0', d)} ALSA=${@bb.utils.contains('PACKAGECONFIG', 'alsa', '1', '0', d)}"

do_compile() {
    oe_runmake kws-detector
}

do_install() {
    install -D -m 0755 ${S}/kws-detector ${D}${bindir}/kws-detector
    install -d ${D}${datadir}/kws-detector
    for f in window.f32 melfb.f32 kws-vt2.ref MODEL-NOTICE; do install -m 0644 ${S}/$f ${D}${datadir}/kws-detector/; done
    if [ "${KWS_BACKEND}" = "rknn" ]; then install -m 0644 ${S}/kws-vt2.rknn ${D}${datadir}/kws-detector/; fi
    install -d ${D}${systemd_system_unitdir}
    sed -e 's|@BACKEND@|${KWS_BACKEND}|' -e 's|@MODEL@|${KWS_MODEL}|' ${S}/kws-detector.service.in > ${D}${systemd_system_unitdir}/kws-detector.service
}

FILES:${PN} += "${datadir}/kws-detector"
# No arecord: the detector opens the capture device itself (--alsa).
