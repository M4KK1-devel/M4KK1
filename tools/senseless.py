#!/usr/bin/env python3
"""Senseless local console adapter with phone and external displays.

The UNIX socket grants console-level access to its owner, including login.
No public listener, guest shell channel or QEMU monitor is exposed.
"""
import argparse
import contextlib
import os
from pathlib import Path
import re
import socket
import stat
import struct
import subprocess
import time


def runtime():
    uid = os.getuid()
    parent = Path(os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{uid}"))
    if not parent.exists():
        parent = Path("/tmp")
    root = parent / f"m4kk1-senseless-{uid}"
    root.mkdir(mode=0o700, exist_ok=True)
    info = root.lstat()
    if not stat.S_ISDIR(info.st_mode) or info.st_uid != uid or info.st_mode & 0o077:
        raise PermissionError("Expected a private runtime directory")
    return root


def storage_args(disk):
    """Attach only a user-selected M4KK1 raw image. Never create or format here."""
    if disk is None:
        return []
    if disk.is_symlink() or not disk.is_file():
        raise ValueError("Expected a regular M4KK1 disk image")
    with disk.open("rb") as source:
        header = source.read(512)
        size = os.fstat(source.fileno()).st_size
    if (len(header) != 512 or header[:8] != b"M4KK1MBR" or
            header[510:] != b"\x55\xaa" or header[450] != 0x83):
        raise ValueError("Expected an image from tools/build/mkdisk.sh")
    start_lba, count = struct.unpack_from("<II", header, 454)
    if start_lba != 2048 or count <= 64 or (start_lba + count) * 512 != size:
        raise ValueError("Invalid M4KK1 partition bounds")
    filename = str(disk.resolve()).replace(",", ",,")
    return ["-boot", "d", "-drive", f"file={filename},format=raw,if=ide,index=0"]


def display_args(phone, external):
    """Separate PCI adapters, scanout buffers and RFB viewers on one VM."""
    return ["-device", "VGA,id=phone", "-device", "secondary-vga,id=external",
            "-vnc", f"unix:{phone},display=phone,share=allow-exclusive",
            "-vnc", f"unix:{external},display=external,share=allow-exclusive"]


def start(path, iso, ram, name, disk=None, windows=False):
    if ram < 2048 or not iso.is_file():
        raise ValueError("Expected an ISO and at least 2048 MiB")
    phone = path.with_name(path.name.removesuffix("-Senseless.sock") + "-Phone.sock")
    for endpoint in (path, phone):
        if endpoint.exists() or endpoint.is_symlink():
            raise FileExistsError(f"Endpoint already exists: {endpoint}")
    os.umask(0o077)
    cmd = ["qemu-system-i386", "-name", name, "-m", str(ram),
           "-cdrom", str(iso.resolve()), "-display", "sdl" if windows else "none", "-monitor", "none",
           "-serial", "none", "-no-reboot"] + display_args(phone, path) + storage_args(disk)
    print(f"Phone (login)  vnc+unix://{phone}", flush=True)
    print(f"{name}  vnc+unix://{path}", flush=True)
    try:
        with subprocess.Popen(cmd) as vm:
            try:
                result = vm.wait()
            except KeyboardInterrupt:
                if vm.poll() is None:
                    vm.terminate()
                return
            if result:
                raise subprocess.CalledProcessError(result, cmd)
    finally:
        for endpoint in (path, phone):
            if endpoint.is_socket():
                endpoint.unlink()


def read(sock, size):
    buf = bytearray()
    while len(buf) < size:
        part = sock.recv(size - len(buf))
        if not part:
            raise ConnectionError("Console closed")
        buf.extend(part)
    return bytes(buf)


def handshake(sock):
    """Negotiate a shared RFB 3.8 session on the private local socket."""
    version = read(sock, 12)
    if version != b"RFB 003.008\n":
        raise ValueError("Expected QEMU RFB 3.8")
    sock.sendall(version)
    if 1 not in read(sock, read(sock, 1)[0]):
        raise PermissionError("Incompatible local transport")
    sock.sendall(b"\x01")
    if read(sock, 4) != bytes(4):
        raise PermissionError("Connection denied")
    sock.sendall(b"\x01")
    w, h, length = struct.unpack(">HH16xI", read(sock, 24))
    if length > 256:
        raise ValueError("Invalid console identity")
    return w, h, read(sock, length).decode("utf-8")


CHORDS = {"phone": (0xffeb, ord("m")), "apps": (0xffeb, ord("r")),
          "next": (0xffe9, 0xff09), "back": (0xff1b,), "enter": (0xff0d,),
          "files": (0xffeb, ord("e")), "bypass": (0xffeb, ord("z")),
          "control": (0xffeb, ord("n")), "lock": (0xffeb, ord("l")),
          "left": (0xff51,), "right": (0xff53,), "up": (0xff52,), "down": (0xff54,)}


def remote(path, action, args):
    with contextlib.closing(socket.socket(socket.AF_UNIX)) as sock:
        sock.settimeout(5)
        sock.connect(str(path))
        w, h, label = handshake(sock)
        if action == "devices":
            role = "phone" if path.name.endswith("-Phone.sock") else "external"
            print(f"{label}  {role}  {w}x{h}  {path}")
        elif action == "key":
            keys = CHORDS[args.key]
            for down, seq in ((1, keys), (0, reversed(keys))):
                for key in seq:
                    sock.sendall(struct.pack(">BB2xI", 4, down, key))
                time.sleep(0.06)
        elif action == "tap":
            if not (0 <= args.x < w and 0 <= args.y < h):
                raise ValueError("Tap outside desktop")
            for mask in (0, 1, 0):
                sock.sendall(struct.pack(">BBHH", 5, mask, args.x, args.y))
                time.sleep(0.08)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", default="m4kk1")
    parser.add_argument("--screen", choices=("phone", "external"), default="external")
    subs = parser.add_subparsers(dest="action", required=True)
    vm = subs.add_parser("start")
    vm.add_argument("iso", type=Path)
    vm.add_argument("--windows", action="store_true", help="open both QEMU displays in SDL windows")
    vm.add_argument("--disk", type=Path, help="writable M4KK1 image for persistent storage")
    vm.add_argument("--ram", type=int, default=2048)
    subs.add_parser("devices")
    key = subs.add_parser("key")
    key.add_argument("key", choices=CHORDS)
    tap = subs.add_parser("tap")
    tap.add_argument("x", type=int)
    tap.add_argument("y", type=int)
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", args.device):
        parser.error("Invalid device ID")
    try:
        root = runtime()
        path = root / (args.device + "-Senseless.sock")
        if args.action == "start":
            start(path, args.iso, args.ram, args.device + " Senseless", args.disk, args.windows)
        elif args.action == "devices":
            for item in sorted([*root.glob("*-Senseless.sock"), *root.glob("*-Phone.sock")]):
                if item.is_socket():
                    remote(item, args.action, args)
        else:
            if args.screen == "phone":
                path = root / (args.device + "-Phone.sock")
            remote(path, args.action, args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
