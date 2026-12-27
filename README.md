# meta-luckfox-pico

A Yocto Project board support layer for the Luckfox Pico Pro Max (Rockchip RV1106G3), on Rockchip's own
`develop-6.12` kernel, Rockchip's vendor U-Boot 2017.09 and the RKNN 2.5.0 NPU runtime. The Pico Mini (RV1103) is
planned as a second machine.

Status: **early.** The layer's own test image (`luckfox-pico-image-minimal`, built with the kas file below) boots on
a Pro Max and passes both on-board checks. The other rows marked "validated" were run on a real board using images
built from these same recipes by the downstream project this layer was split from.

## What you get

| Piece | Recipe | Notes |
|---|---|---|
| Machine `luckfox-pico-max` | `conf/machine/luckfox-pico-max.conf` | Cortex-A7 hard float, Thumb-2, console on UART2 through the FIQ debugger (`ttyFIQ0`, 115200) |
| Kernel 6.12 | `linux-rockchip-rv1106` | `rockchip-linux/kernel` develop-6.12, pinned; `rv1106_defconfig` plus this layer's fragments; our own board device tree on Rockchip's `rv1106.dtsi` |
| NPU driver | in the kernel tree (rknpu 0.9.8) | a module, `kernel-module-rknpu`, loaded at boot; two patches (32-bit ARM build, a dma-buf reference fix) |
| Bootloader | `u-boot-rockchip-rv1106` | vendor U-Boot (`next-dev`), SPL, OP-TEE (the PSCI provider), DDR blob from `rkbin-rv1106`; boots `/boot/zImage` from the `rootfs` partition |
| NPU runtime | `rknn-runtime` | `librknnmrt` 2.5.0, the glibc armhf build, fetched from `airockchip/rknn-toolkit2` at the v2.5.0 tag |
| NPU golden test | `rknn-smoketest` | Rockchip's mobilenet_v1 demo model classifies a dog and a cat; `rknn-smoketest-run` prints PASS or FAIL |
| Mic capture test | `luckfox-mic-check` | 3 s from the header I2S mic; `luckfox-mic-check-run` prints the level and PASS or FAIL |
| Keyword spotting | `kws-detector` | live keyword spotting on the header mic, the model on the NPU (Speech Commands keywords); a systemd service with events on the journal and a local socket |
| Crypto engine | `rk-cryptodev-rules` | Rockchip's `/dev/crypto` (the only route to the engine's algorithms), narrowed to root |
| Test image | `luckfox-pico-image-minimal` | core-image-minimal plus the above and dropbear |

## Build

```
kas build kas/luckfox-pico-max.yml
```

The kas file pins bitbake, openembedded-core and meta-yocto (Yocto `wrynose`). The only dependency the layer itself
declares is `core`. Building accepts Rockchip's RKNN SDK licence for the runtime (`LICENSE_FLAGS_ACCEPTED +=
"rockchip-rknn"`). Read it first: `LICENSE` in `airockchip/rknn-toolkit2`. The layer ships no Rockchip binaries; every
blob is fetched at build time from Rockchip's own repositories, pinned by commit.

Write `build/tmp/deploy/images/luckfox-pico-max/luckfox-pico-image-minimal-luckfox-pico-max.rootfs.wic` to a TF card
(`bmaptool copy` or `dd`). The card's layout is `files/wic/luckfox-pico-sd.wks.in`: the idblock at sector 64, U-Boot at
1088, a redundant U-Boot environment, and the root filesystem as partition 5. The board used for validation boots from
the TF card; a board whose SPI NAND holds a bootable image may need it erased or bypassed first (not yet tested here).

## Console and first boot

The console is UART2 at 115200 8N1, 3.3 V: header pin 1 is the board's TX (GPIO1_B2), pin 2 its RX (GPIO1_B3), plus
ground. Use a 3.3 V adapter; some boards ship with the header unsoldered.

The kas build sets a bench login: `root` with no password, on the console and over ssh (dropbear). That's the
`EXTRA_IMAGE_FEATURES` line in `kas/luckfox-pico-max.yml`; drop it for any board that isn't on your bench.

Once logged in:

```
rknn-smoketest-run       # NPU: Rockchip's mobilenet model on a dog and a cat, PASS or FAIL
luckfox-mic-check-run    # 3 s from the header I2S mic, the level, PASS or FAIL
journalctl -u kws-detector -f    # say "yes", "no", "up", "down", ... near the mic
```

## Validation matrix

"Validated" means it was run on a Pro Max and the result was recorded and checked by script; the human review of
those records is still open for every row. "Built" means it's in the kernel or image but hasn't been tested on a
board.

| Feature | State | Result |
|---|---|---|
| Boot to login (TF card, vendor U-Boot, OP-TEE) | validated | many boots, 2026-12-20..26 |
| Ethernet (embedded RK630 PHY) | validated | 100 Mbps full duplex, DHCP |
| NPU driver and runtime | validated | rknpu 0.9.8, runtime 2.5.0; Rockchip's demo model gives the expected classes; a model converted with rknn-toolkit2 2.5.0 matches the toolkit's simulator class for class |
| NPU keyword model | validated | 4,890 test clips: board 95.17 % accurate, 99.80 % agreement with the simulator; 0.8 ms per inference |
| Header I2S mic | validated | capture at 16 kHz; live keyword test 57/60 keywords, 1 false alarm |
| Keyword spotting service | validated, with an open risk | 60/60 events match the CPU reference; 13 % of one core; survives SIGKILL and losing its audio source. Idle: 1 unexplained wake in 1 h 58 min with nobody at the bench, but an earlier unrecorded hour on the same build had 25 (unexplained), and mouse clicks near the board are heard as "up" |
| Watchdog | validated | resets a hung kernel and a hung userspace |
| pstore (ramoops) | validated | a panic's log survives the reset and is archived on the next boot |
| Crypto engine (`/dev/crypto`) | validated | SHA-256 and AES-CBC on the engine match the kernel's software code on 100 random inputs; about 93 MB/s against 14..22 MB/s in software |
| Hardware RNG | validated | FIPS 140-2 on 10 MB: 1 block in 4,194 failed (within normal) |
| Thermal | validated | trip points 75/85 °C passive, 115 °C critical; about 47 °C idle |
| CPU frequency | validated, capped | `vdd_arm` is a fixed 900 mV regulator; the points above 1296 MHz are removed |
| Test image boots and passes `rknn-smoketest-run` and `luckfox-mic-check-run` | validated | 2026-12-27, one board: boots to login with no failed units; dog and cat classified (top1 156 and 283); 3 s mic capture |
| UART, PWM, SARADC, GPIO on the header; I2C (HTU21D); SPI TFT (ILI9341) | built | drivers in the kernel; board tests pending |
| SPI NAND (MTD/UBI) | built | storage tests pending; booting from NAND not supported yet |
| USB device mode (ECM, ACM) and host mode | built | not tested (no host or USB device at the bench) |
| Video encoder (MPP), RGA | not supported | RGA's 6.12 module needs an unexported mm symbol on 32-bit ARM, so it's off |
| Camera (MIPI CSI, ISP) | excluded | not tested and off in the kernel |

## Why it's built like this

Each of these cost at least one failed boot:

1. `kernel.bbclass` ignores `KBUILD_DEFCONFIG`, so the recipe copies `rv1106_defconfig` itself. Without it the build
   falls back to `multi_v7_defconfig`, which lacks `CPU_RV1106`, and every clocked device defers forever.
2. On 6.12, `rv1106_defconfig`'s `FIQ_DEBUGGER_FIQ_GLUE` hangs the kernel silently right after "Switching to
   timer-based delay loop". It's off here, and the FIQ debugger runs in IRQ mode.
3. `rv1106_defconfig` has the 8250 console off, so `earlycon=` prints nothing. It's on here, along with a larger log
   buffer.
4. The kernel's first PSCI call oopses without OP-TEE, so SPL must load BL32 (Rockchip's `rv1106-optee.config`).
5. 6.12's `regulator-fixed` refuses a voltage range. `vdd_arm` is fixed at 900 mV, and the 1416/1512/1608 MHz points
   are removed because 900 mV doesn't cover them.
6. Only U-Boot muxes the TF card's pins, so the kernel's device tree needs the `sdmmc` pinctrl.
7. The board device tree needs `"rockchip,rv1106"` in `compatible` (mach-rockchip, PM, cpuinfo, the USB PHY).
8. The NPU interrupt needs `interrupt-names = "npu_irq"`.
9. Under GCC 15, U-Boot 2017.09 needs `-std=gnu11`, no `-Werror`, a host `cc` shim and its own copy of rkbin.
   `SPL_EFI_PARTITION` lets SPL find U-Boot on a GPT card, and `boot.scr` must come from the vendor's own `mkimage`.
10. In this U-Boot, `setexpr` writes hex while `test -gt` reads decimal; that matters to any boot counter you add.
11. The RV1106 runtime is `librknnmrt` (the mini runtime), and only its glibc `armhf` build works with Yocto's glibc.
    Rockchip publishes that build only from 2.5.0 on.
12. The vendor crypto driver registers its algorithms as internal at priority 0, so AF_ALG can't use them; Rockchip's
    `/dev/crypto` can. The driver asks for mode 0666, and this layer narrows it to root.
13. rknpu 0.9.8 doesn't keep its own reference to the dma-buf it allocates, so closing the buffer fd before
    `RKNPU_MEM_DESTROY` (or exiting with the buffer fd above the device fd, the usual layout) frees it under the
    driver and panics the kernel. Patch 0002 fixes it; it's submitted to Rockchip as
    [rockchip-linux/kernel#403](https://github.com/rockchip-linux/kernel/pull/403).

## Licences

The layer's own recipes, scripts and C sources are MIT (`COPYING.MIT`). The kernel and U-Boot are GPL-2.0. Rockchip's
rkbin blobs and the RKNN runtime are under their own licences: they're fetched at build time, their LICENSE files
ship in the packages, and the runtime is gated by `LICENSE_FLAGS`. The keyword model was trained on Speech Commands
v0.02 (CC BY 4.0, see `recipes-voice/kws-detector/files/MODEL-NOTICE`).

## Related layers

[meta-rv110x](https://github.com/rzeldent/meta-rv110x) covers more Luckfox boards (SD and SPI NAND, camera) on
`linux-yocto-dev` with RV1106 patches, or on Luckfox's 5.10 kernel, with NPU driver 0.9.2 and runtime 1.6.0. This
layer differs in using Rockchip's develop-6.12 kernel with rknpu 0.9.8 and runtime 2.5.0.

## Maintainer

Chris Slothouber <chris@praqsys.net>

Supported Yocto release: `wrynose`.

## Contributing

Open an issue or a pull request on GitHub, or mail a patch (`git format-patch`) to the maintainer. Board reports are
welcome too: which board, which test, what you saw. For a change to a recipe, say what you built and, if you can, what
you ran on a board.

## Security

See `SECURITY.md`.
