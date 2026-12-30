#!/usr/bin/env python3
"""Generic serial capture: boot ISO, optionally send lines, dump raw log.

usage: serial_capture.py <iso> <out.log> [seconds] [cmd1 cmd2 ...]
Each command is sent after the 'm4sh ~>' prompt (or READY regex via env).
"""
import subprocess, sys, time, select, re

iso, out = sys.argv[1], sys.argv[2]
secs = int(sys.argv[3]) if len(sys.argv) > 3 else 60
cmds = sys.argv[4:]
mem = "2048"
cmd = ["qemu-system-i386", "-cdrom", iso, "-m", mem,
       "-vga", "std", "-serial", "stdio", "-display", "none",
       "-net", "none", "-no-reboot"]
p = subprocess.Popen(cmd, stdin=subprocess.PIPE,
                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
buf = b""
t0 = time.time()
sent = False


def plain(b):
    return re.sub(rb"\x1b\[[0-9;]*[A-Za-z]", b"", b)


def pump(sec):
    global buf
    end = time.time() + sec
    while time.time() < end:
        r, _, _ = select.select([p.stdout], [], [], 0.3)
        if r:
            c = p.stdout.read1(65536)
            if c:
                buf += c


while time.time() - t0 < secs:
    pump(1.0)
    pb = plain(buf)
    if cmds and not sent and b"m4sh ~>" in pb:
        time.sleep(3)
        pump(3)
        for c in cmds:
            p.stdin.write(c.encode() + b"\n")
            p.stdin.flush()
            time.sleep(2.5)
            pump(3)
        sent = True
    if b"EXC" in pb and sent:
        pump(3)
        break
try:
    p.stdin.write(b"\x01x")
    p.stdin.flush()
except Exception:
    pass
p.kill()
open(out, "wb").write(buf)
print("wrote", out, len(buf), "bytes")
