# The header microphone capture test for the Luckfox Pico Pro Max (I2S MEMS mic on I2S0, the board device tree's
# simple-audio-card): `luckfox-mic-check-run` records 3 s and prints PASS or FAIL.
SUMMARY = "Header microphone capture test (Luckfox Pico Pro Max)"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"
SRC_URI = "file://luckfox-mic-check.c file://luckfox-mic-check-run"
S = "${UNPACKDIR}"
COMPATIBLE_MACHINE = "rv1106"

do_compile() {
    ${CC} ${CFLAGS} ${LDFLAGS} -o ${B}/luckfox-mic-check ${S}/luckfox-mic-check.c -lm
}
do_install() {
    install -D -m 0755 ${B}/luckfox-mic-check ${D}${bindir}/luckfox-mic-check
    install -m 0755 ${S}/luckfox-mic-check-run ${D}${bindir}/luckfox-mic-check-run
}
# arecord is part of alsa-utils-aplay in OE.
RDEPENDS:${PN} = "alsa-utils-aplay"
