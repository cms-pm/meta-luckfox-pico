# Security

## Reporting a problem

Mail the maintainer, Chris Slothouber <chris@praqsys.net>, or use GitHub's private vulnerability reporting on this
repository. Please don't open a public issue for a security problem. Say which commit of the layer you built, what
you found, and how to reproduce it if you can.

## Scope

This layer's own files: the recipes, the kernel and U-Boot configuration and patches, the device tree, the image, and
the C sources (the board checks and the keyword spotter).

Problems in Rockchip's kernel, U-Boot, rkbin blobs or RKNN runtime belong with Rockchip, but tell us too: the layer
can carry a fix or turn something off, as it does with patch 0002 for rknpu.

## What the layer does and doesn't do

- The test image's kas build logs in as root with no password (`kas/luckfox-pico-max.yml`). It's for a bench, not a
  network.
- Rockchip's `/dev/crypto` is narrowed to root (`rk-cryptodev-rules`); the driver's default is 0666.
- The image has no firewall and no secure boot. The vendor U-Boot doesn't verify the kernel it loads.
- The pinned kernel, U-Boot and runtime are only updated when the layer moves its pins; there are no automatic
  security updates.
