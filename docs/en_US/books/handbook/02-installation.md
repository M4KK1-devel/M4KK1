# Build and first boot

[Contents](../../../README.md) · [构建与首次启动](../../../zh_CN/books/handbook/02-installation.md)

Build from the checkout root on Linux or WSL. Replace the ISO path below with the newly built full image. Follow the first boot account prompts. Use a separate test disk to verify persistence across boots.

    make iso
    qemu-system-i386 -m 4096 -vga std -serial stdio -cdrom output/*-full.iso

Reference · [tools/build/build_krn.sh](../../../../tools/build/build_krn.sh)
