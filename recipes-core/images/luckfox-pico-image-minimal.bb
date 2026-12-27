# The layer's test image: core-image-minimal plus the NPU runtime, the board's two on-board checks (the NPU golden test
# and the header mic capture test) and the keyword spotter, with ssh for a headless board. On the board:
#   rknn-smoketest-run       NPU golden test, PASS or FAIL
#   luckfox-mic-check-run    header mic capture test, PASS or FAIL
# Needs LICENSE_FLAGS_ACCEPTED += "rockchip-rknn" (the RKNN runtime's licence; see the README).
require recipes-core/images/core-image-minimal.bb
SUMMARY = "Luckfox Pico minimal image with the NPU runtime and the board checks"
IMAGE_FEATURES += "ssh-server-dropbear"
IMAGE_INSTALL:append = " kernel-module-rknpu rknn-runtime rknn-smoketest luckfox-mic-check kws-detector alsa-utils-aplay \
                         u-boot-rockchip-rv1106-env rk-cryptodev-rules"
COMPATIBLE_MACHINE = "rv1106"
