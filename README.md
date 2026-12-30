# meta-luckfox-pico

<p align="center">
  <a href="COPYING.MIT"><img src="https://img.shields.io/badge/license-MIT-blue?style=flat-square" alt="License: MIT"></a>
  <img src="https://img.shields.io/badge/Yocto-wrynose-1F6FB4?style=flat-square" alt="Yocto: wrynose">
  <img src="https://img.shields.io/badge/build-kas-555555?style=flat-square" alt="Build: kas">
</p>
<p align="center">
  <img src="https://img.shields.io/badge/SoC-Rockchip%20RV1106G3-E2231A?style=flat-square" alt="SoC: Rockchip RV1106G3">
  <img src="https://img.shields.io/badge/CPU-Cortex--A7-0091BD?style=flat-square&logo=arm&logoColor=white" alt="CPU: Arm Cortex-A7">
  <img src="https://img.shields.io/badge/board-Luckfox%20Pico%20Pro%20Max-2E7D32?style=flat-square" alt="Board: Luckfox Pico Pro Max">
</p>
<p align="center">
  <img src="https://img.shields.io/badge/Linux-6.12-FCC624?style=flat-square&logo=linux&logoColor=black" alt="Linux 6.12">
  <img src="https://img.shields.io/badge/U--Boot-2017.09-0B4F79?style=flat-square" alt="U-Boot 2017.09">
  <img src="https://img.shields.io/badge/OP--TEE-v1.14-6A1B9A?style=flat-square" alt="OP-TEE v1.14">
  <img src="https://img.shields.io/badge/NPU-RKNN%202.5.0-7C3AED?style=flat-square" alt="NPU: RKNN 2.5.0">
  <img src="https://img.shields.io/badge/init-systemd-30D475?style=flat-square&logo=systemd&logoColor=white" alt="init: systemd">
</p>

A Yocto Project board support layer for the Luckfox Pico Pro Max (Rockchip RV1106G3), on Rockchip's own
`develop-6.12` kernel, Rockchip's vendor U-Boot 2017.09 and the RKNN 2.5.0 NPU runtime. The Pico Mini (RV1103) is
planned as a second machine.

Status: **early.** The layer's own test image (`luckfox-pico-image-minimal`, built with the kas file below) boots on
a Pro Max and passes both on-board checks. The other rows marked "validated" were run on a real board using images
built from these same recipes by the downstream project this layer was split from.

## What you get

| Piece | Recipe | Notes |
|---|---|---|
| Machine `luckfox-pico-max` | `conf/machine/luckfox-pico-max.conf` | Cortex-A7 hard float, Thumb-2, console on UART2 (`ttyS2`, 115200; Rockchip's FIQ debugger, `ttyFIQ0`, with `LUCKFOX_FIQ_DEBUGGER`) |
| Kernel 6.12 | `linux-rockchip-rv1106` | `rockchip-linux/kernel` develop-6.12, pinned; `rv1106_defconfig` plus this layer's fragments (full preemption, high-resolution timers, io_uring, USB serial); our own board device tree on Rockchip's `rv1106.dtsi`; two SPI NAND speed patches (0003, 0004) |
| NPU driver | in the kernel tree (rknpu 0.9.8) | a module, `kernel-module-rknpu`, loaded at boot; two patches (32-bit ARM build, a dma-buf reference fix) |
| Bootloader | `u-boot-rockchip-rv1106` | vendor U-Boot (`next-dev`), SPL, OP-TEE (the PSCI provider), DDR blob from `rkbin-rv1106`; boots `/boot/zImage` from the `rootfs` partition |
| NPU runtime | `rknn-runtime` | `librknnmrt` 2.5.0, the glibc armhf build, fetched from `airockchip/rknn-toolkit2` at the v2.5.0 tag |
| NPU golden test | `rknn-smoketest` | Rockchip's mobilenet_v1 demo model classifies a dog and a cat; `rknn-smoketest-run` prints PASS or FAIL |
| Mic capture test | `luckfox-mic-check` | 3 s from the header I2S mic; `luckfox-mic-check-run` prints the level and PASS or FAIL |
| Keyword spotting | `kws-detector` | live keyword spotting on the header mic, the model on the NPU (Speech Commands keywords); a systemd service with events on the journal and a local socket |
| SPI NAND | in the kernel and board device tree | the on-board Winbond W25N02KV (256 MiB) on the FSPI controller at 100 MHz quad; MTD partitions from the device tree (a read-only 4 MiB boot area, a 64 MiB test partition, the rest free); UBI and UBIFS |
| USB host | device tree, kernel | the Type-C port starts as a host (a role switch: the board has no CC controller and no ID pin on the connector); CDC ACM and the common USB-serial bridges (FTDI, Silicon Labs CP210x, WCH CH34x, Prolific PL2303) |
| Crypto engine | `rk-cryptodev-rules` | Rockchip's `/dev/crypto` (the only route to the engine's algorithms), narrowed to root |
| Test image | `luckfox-pico-image-minimal` | core-image-minimal plus the above and dropbear; io_uring for root only |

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

## Development and release builds

The layer builds for release unless asked otherwise. Its development settings are variables in
`conf/machine/luckfox-pico-max.conf`, each defaulting to the release side:

| Variable | Release (`0`, default) | Development (`1`) |
|---|---|---|
| `LUCKFOX_DEV` | sets the defaults of `LUCKFOX_UBOOT_INTERRUPT` and `LUCKFOX_KERNEL_DEBUG` | |
| `LUCKFOX_UBOOT_INTERRUPT` | U-Boot boots at once and never reads the console (`CONFIG_BOOTDELAY=-2`) | waits a second for a key, so the console reaches the U-Boot prompt |
| `LUCKFOX_FIQ_DEBUGGER` | the console is the standard 8250 driver on UART2 (`ttyS2`) | Rockchip's FIQ debugger on the same pins (`ttyFIQ0`), as on the stock board. Not set by `LUCKFOX_DEV`: its debugger mode is open to anyone at the console, and its writes busy-wait on the UART with interrupts off (tens of milliseconds of latency under console traffic) |
| `LUCKFOX_KERNEL_DEBUG` | debugfs can't be mounted or read, SysRq's kernel default 0 (see below), `/dev/mem` limited to device memory (`rv1106-release.cfg`) | debugfs, SysRq and `/dev/mem` as the base config has them |

For a development build of the test image: `kas build kas/luckfox-pico-max.yml:kas/dev.yml`, or `LUCKFOX_DEV = "1"` in
`local.conf`. A distro that has its own notion of development and release builds sets these from it. Notes:

- SysRq's kernel default only lasts until userspace sets it: systemd's `50-default.conf` sets `kernel.sysrq = 16`
  (sync only) at boot, in both builds. A product that wants it off sets `kernel.sysrq = 0` in its own sysctl.d.
- U-Boot's `bootdelay` lives in its environment on the card: a card that has saved an environment keeps its old value
  until the environment is reset (`env default -a; env save`, or a new card).
- `LUCKFOX_FIQ_DEBUGGER` stays off in development builds too; set it on its own (`LUCKFOX_FIQ_DEBUGGER = "1"`) for
  the stock board's console. It picks the device tree (`rv1106g-luckfox-pico-pro-max-fiq.dtb`), the kernel's console
  driver and the console name together.
- The bench login (`root`, no password) is the kas file's, not one of these settings; drop it for any board off your
  bench.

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
| Test image boots and passes `rknn-smoketest-run` and `luckfox-mic-check-run` | validated | 2026-12-27, 2026-12-28, and 2026-12-30 for this release, one board: boots to login with no failed units; dog and cat classified (cat top1 283); 3 s mic capture; `kernel.io_uring_disabled = 1` (root only) |
| UART, PWM, SARADC, GPIO on the header; I2C (HTU21D); SPI TFT (ILI9341) | built | drivers in the kernel; board tests pending |
| SPI NAND (MTD/UBI) | validated | Winbond W25N02KV, 256 MiB, at 100 MHz quad: reads 21 MB/s, writes 4.3 MB/s; 64 MiB written and read back equal; UBIFS survives a reboot and two power cuts (one while writing). Booting from NAND isn't supported yet |
| USB host mode | validated | 2026-12-30: host by default on the Type-C port (an OTG adapter, the board powered from the header's 5 V); a full-speed CDC ACM device enumerated at boot, `cdc_acm` bound, `/dev/ttyACM0`. The other USB serial drivers (FTDI, CP210x, CH34x, PL2303) are built, not tested |
| Console (8250, `ttyS2`) and the release settings | validated | 2026-12-30, the test image's defaults: the console on `ttyS2` from early boot, no FIQ debugger; U-Boot boots without offering to stop; debugfs can't be mounted |
| USB device mode (ECM, ACM) | built | switched at run time through debugfs (`/sys/kernel/debug/usb/ffb00000.usb/mode`, development builds); not tested on a board |
| Video encoder (MPP), RGA | not supported | RGA's 6.12 module needs an unexported mm symbol on 32-bit ARM, so it's off |
| Camera (MIPI CSI, ISP) | excluded | not tested and off in the kernel |

## Kernel patches

Applied by `linux-rockchip-rv1106` on top of the pinned develop-6.12 commit, in `recipes-kernel/linux/files/`:

| Patch | What it does | Upstream |
|---|---|---|
| 0001 rknpu: build for 32-bit ARM | lets Rockchip's rknpu 0.9.8 build for the RV1106's Cortex-A7 | not applicable (rknpu is arm64-first) |
| 0002 rknpu: keep a reference to the dma-bufs it allocates | fixes a use-after-free and kernel panic when a buffer fd is closed before the driver frees the buffer | submitted, [rockchip-linux/kernel#403](https://github.com/rockchip-linux/kernel/pull/403) |
| 0003 mtd: spinand: busy-wait status polling | polls the SPI NAND's busy bit without sleeping (`spinand.busy_poll`, on by default); page-timing counters as module parameters, off unless `spinand.page_timing` is set | pending |
| 0004 spi: rockchip-sfc: spin on the DMA completion | waits for the controller's DMA by spinning, not sleeping (`spi_rockchip_sfc.dma_spin`, on by default), 2 s timeout kept. The spin runs at the reader's priority, so a real-time reader of the NAND keeps the CPU for the whole transfer | pending |
| 0005 seccomp: build the action cache before taking siglock | installing a seccomp filter (every sshd login, every sandboxed systemd service start) held interrupts off for about 1 ms on this CPU; the cache is now built before the lock | pending |

Patches 0003 and 0004 together take SPI NAND reads from 13.6 to 21 MB/s on this board. Both are runtime switches
(`/sys/module/spinand/parameters/busy_poll`, `/sys/module/spi_rockchip_sfc/parameters/dma_spin`).

## Why it's built like this

Each of these cost at least one failed boot:

1. `kernel.bbclass` ignores `KBUILD_DEFCONFIG`, so the recipe copies `rv1106_defconfig` itself. Without it the build
   falls back to `multi_v7_defconfig`, which lacks `CPU_RV1106`, and every clocked device defers forever.
2. On 6.12, `rv1106_defconfig`'s `FIQ_DEBUGGER_FIQ_GLUE` hangs the kernel silently right after "Switching to
   timer-based delay loop". It's off here, and the FIQ debugger, when `LUCKFOX_FIQ_DEBUGGER` turns it on, runs in IRQ
   mode. By default the console is the standard 8250 driver instead.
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
14. The SPI NAND's ID is read before the controller's sampling is tuned, and the vendor device tree leaves the flash
    pins floating, so tuning fails and the controller drops to a slow clock. The board device tree claims the pins
    with pull-ups (`fspi_pins_pu`); with them tuning passes and the controller runs at 100 MHz.
15. `rv1106_defconfig` has no high-resolution timers, so every `usleep_range()` in the SPI NAND core waits for the next
    100 Hz tick, and the flash read at 202 kB/s. They're on here. `MTD_OF_PARTS` is on too, so the partitions come
    from the device tree.
16. At 100 MHz the flash moves a page in about 40 us, and sleeping costs as much as the transfer. Patch 0003 polls the
    chip's busy bit without sleeping (`spinand.busy_poll`), and patch 0004 spins on the controller's DMA completion
    (`spi_rockchip_sfc.dma_spin`). Together they take reads from 13.6 to 21 MB/s. Both are on by default and can be
    switched off at run time under `/sys/module/*/parameters/`. The chip's sequential read mode would be faster still,
    but it bypasses the on-die ECC, so it isn't used.

## Changes

- **Unreleased:** release builds by default (`LUCKFOX_DEV`, `LUCKFOX_UBOOT_INTERRUPT`, `LUCKFOX_KERNEL_DEBUG`: U-Boot's
  autoboot can no longer be stopped at the console, and debugfs is closed, unless a build asks for development;
  `kas/dev.yml`); the console is `ttyS2` on the standard 8250 driver, with Rockchip's FIQ debugger (`ttyFIQ0`) behind
  `LUCKFOX_FIQ_DEBUGGER`; USB host mode by default on the Type-C port (a role switch in the device tree: an OTG
  adapter was never seen with the stock extcon); `rknpu-rules` (`/dev/rknpu` for the `npu` group); kws-detector
  captures from ALSA itself (`--alsa`), runs as its own user (`kws`: `audio`, `npu`), keeps its event socket to its
  group and exits if its audio source is lost; rkbin's `RV1106_DDRBIN_UART` (the DDR blob's console port); U-Boot's
  fragment check reads each option's last setting; patch 0005 (seccomp filters installed without holding interrupts off); patch 0003's page timing
  off by default (`spinand.page_timing`); `ROCKCHIP_DEBUG` off (it never registered on this board).
- **2026-12-28:** full kernel preemption and high-resolution timers; io_uring (root only in the test image); USB serial
  drivers for host mode; SPI NAND validated (pin pull-ups, 100 MHz quad, the device tree's partitions, patches 0003 and
  0004 for 21 MB/s reads); kws-detector locks its memory (`mlockall`).
- **2026-12-27:** first publication.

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
