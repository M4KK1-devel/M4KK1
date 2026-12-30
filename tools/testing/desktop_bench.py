#!/usr/bin/env python3
"""
M4KK1 Native Desktop Benchmark & Interaction Probe (i386 QEMU)
Repeatable benchmark for:
  1. IDLE        (8s at rest)
  2. WIN_SWITCH  (8s Alt+Tab capsule, Sys+Tab Coverflow, Sys+Space overview, Sys+N, Sys+M)
  3. WIN_DRAG    (8s continuous window drag on Files / Sys+E)
  4. TERM_SCROLL (Terminal command and verified scrollback via Ctrl+Alt+T)
Records Copland presentation intervals, host QEMU CPU%, redraw stats, and PNGs.
Requires SPRACH_FPS_DIAG=1 and --full-test except for --login-only.
"""
import argparse
import math
import tempfile
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
import zlib

FPS_RE = re.compile(r"\[FPS\]\s+(\d+)\s+FPS.*?loop=(\d+)ms(?:\s+p95=(\d+)ms)?")
COMP_RE = re.compile(r"\[COMP\]\s+full=(\d+)\s+incr=(\d+)\s+px=(\d+)\s+blits=(\d+)")


def ppm_to_png(ppm_path, png_path):
    with open(ppm_path, "rb") as f:
        magic = f.readline().strip()
        if magic != b"P6":
            raise ValueError("Invalid screendump")
        line = f.readline()
        while line.startswith(b"#"):
            line = f.readline()
        w, h = map(int, line.split())
        _maxv = int(f.readline().strip())
        rgb = f.read(w * h * 3)
    if len(rgb) != w*h*3 or _maxv != 255:
        raise ValueError("Incomplete PPM")
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", ihdr) +
           chunk(b"IDAT", zlib.compress(bytes(raw), 6)) +
           chunk(b"IEND", b""))
    with open(png_path, "wb") as f:
        f.write(png)


def read_proc_cpu(pid):
    try:
        with open(f"/proc/{pid}/stat", "r") as f:
            parts = f.read().split()
        return int(parts[13]) + int(parts[14])
    except (OSError, ValueError, IndexError) as exc:
        raise RuntimeError("cannot sample QEMU host CPU") from exc


class SerialTail:
    def __init__(self, path):
        self.path = path
        self.pos = 0

    def read_new_lines(self):
        if not os.path.exists(self.path):
            return []
        with open(self.path, "rb") as f:
            f.seek(self.pos)
            data = f.read()
            data = data[:data.rfind(b"\n")+1]
            self.pos += len(data)
        if not data:
            return []
        lines = [ln.decode("utf-8", "replace").rstrip("\r") for ln in data.split(b"\n") if ln]
        for line in lines:
            if re.search(r"\[PF\] SEGV|\[EXC\]|PANIC|heartbeat stalled", line):
                raise RuntimeError(f"guest fault: {line}")
        return lines


class Mon:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            self.s.connect(path)
        except OSError:
            self.s.close()
            raise
        self.s.settimeout(8)
        self.prompt()

    def prompt(self):
        data = b""
        while not data.endswith(b"(qemu) "):
            part = self.s.recv(65536)
            if not part:
                raise RuntimeError("QEMU monitor disconnected")
            data += part

    def cmd(self, c):
        self.s.sendall((c + "\n").encode())
        self.prompt()

    def sendkey(self, k):
        self.cmd(f"sendkey {k} 40")

    def mouse_move(self, dx, dy):
        self.cmd(f"mouse_move {dx} {dy}")

    def mouse_button(self, mask):
        self.cmd(f"mouse_button {mask}")

    def screendump_png(self, tmp_dir, name):
        ppm = os.path.join(tmp_dir, f"{name}.ppm")
        png = os.path.join(tmp_dir, f"{name}.png")
        self.cmd(f"screendump {ppm}")
        ppm_to_png(ppm, png)
        os.unlink(ppm)


def terminal_painted(ppm):
    """Reject the allocated but still black 680x456 terminal surface."""
    with open(ppm, "rb") as f:
        if f.readline().strip() != b"P6":
            return False
        line = f.readline()
        while line.startswith(b"#"):
            line = f.readline()
        w, h = map(int, line.split())
        if w < 740 or h < 496 or f.readline().strip() != b"255":
            return False
        rgb = f.read()
    if len(rgb) != w*h*3:
        return False
    # The first line of the terminal banner contains antialiased glyphs.
    colors = {rgb[i:i+3] for y in range(66, 83)
              for i in range((w*y+80)*3, (w*y+240)*3, 3)}
    return len(colors) >= 4


def settled_frame(mon, ppm):
    """Require three matching desktop bodies. Keep the live clock in the PNG."""
    previous = None
    streak = 0
    end = time.monotonic() + 8
    while time.monotonic() < end:
        mon.cmd(f"screendump {ppm}")
        with open(ppm, "rb") as stream:
            stream.readline()
            width = int(stream.readline().split()[0])
            stream.readline()
            body = stream.read()[30*width*3:]
        streak = streak + 1 if body == previous else 1
        if streak == 3:
            return body
        previous = body
        time.sleep(0.16)
    raise RuntimeError("desktop body did not settle")


def checked_shot(mon, ser, directory, tag, key, state, name):
    """Require a fresh guest event, a committed frame and changed pixels."""
    ser.read_new_lines()
    before = os.path.join(directory, "before.ppm")
    pixels = settled_frame(mon, before)
    os.unlink(before)
    start = time.monotonic()
    mon.sendkey(key)
    seen = False
    while time.monotonic() - start < 35:
        for line in ser.read_new_lines():
            if state in line and (not state.startswith("[SCENE]") or line.endswith(state)):
                seen = True
            elif seen and re.search(r"\[PRESENT\] [0-9]+", line):
                elapsed = time.monotonic() - start
                ppm = os.path.join(directory, "candidate.ppm")
                changed = settled_frame(mon, ppm) != pixels
                if changed and (name != "terminal" or terminal_painted(ppm)):
                    ppm_to_png(ppm, os.path.join(directory, f"{tag}_{name}.png"))
                    os.unlink(ppm)
                    print(f"[SHOT] {name} event_to_present_host_ms={elapsed*1000:.1f}", flush=True)
                    return
                os.unlink(ppm)
        time.sleep(0.01)
    raise RuntimeError(f"{name}: missing {state}, presentation or pixel change")


def stress_switch(mon, ser, count):
    """Exercise open/close and overview transitions, one presentation at a time."""
    sequence = [("meta_l-tab", 2), ("esc", 0), ("meta_l-spc", 3),
                ("meta_l-spc", 4), ("esc", 0), ("meta_l-r", 1),
                ("esc", 0), ("meta_l-n", 8), ("esc", 0)]
    latencies = []
    for step in range(count):
        key, target = sequence[step % len(sequence)]
        ser.read_new_lines()
        start = time.monotonic()
        mon.sendkey(key)
        seen = presented = False
        while time.monotonic() - start < 20:
            for line in ser.read_new_lines():
                scene = re.search(r"\[SCENE\] (\d+)", line)
                if scene:
                    seen = int(scene.group(1)) == target
                if seen and re.search(r"\[PRESENT\] [0-9]+", line):
                    presented = True
                    break
            if presented:
                break
            time.sleep(0.01)
        if not presented:
            raise RuntimeError(f"transition {step+1}/{count} {key} missing scene {target} or flip")
        latencies.append((time.monotonic()-start)*1000)
        # Allow time for modifier release before the next shortcut.
        time.sleep(max(0, 0.12 - latencies[-1]/1000))
        print(f"[SWITCH] {step+1}/{count} {key} scene={target} ms={latencies[-1]:.1f}", flush=True)
    print(f"Host dispatch to observed flip P95 {sorted(latencies)[math.ceil(.95*count)-1]:.1f} ms")


def percentile(values, pct):
    return sorted(values)[math.ceil(len(values)*pct/100)-1] if values else "N/A"


def measure_phase(name, ser, qemu_pid, duration, action_fn=None, period=0.30):
    clk = os.sysconf(os.sysconf_names["SC_CLK_TCK"])
    ser.read_new_lines()
    t0 = time.monotonic()
    c0 = read_proc_cpu(qemu_pid)
    fps_list = []
    presentations = []
    compose = []
    damaged = 0
    scrolled = 0
    comp_full = 0
    comp_incr = 0
    comp_px = 0
    comp_blits = 0

    end = t0 + duration
    step = 0
    while time.monotonic() < end:
        if action_fn:
            action_fn(step)
            step += 1
        time.sleep(max(0, min(period, end - time.monotonic())))
        for ln in ser.read_new_lines():
            if "[TERM] SCR " in ln:
                scrolled += 1
            m = FPS_RE.search(ln)
            if m:
                fps_list.append(int(m.group(1)))
            event = re.search(r"\[PRESENT\] (\d+)", ln)
            if event:
                presentations.append(int(event.group(1)))
                sample = re.search(r"compose_ms=(\d+)", ln)
                if sample:
                    compose.append(int(sample.group(1)))
            elif "[PRESENT]" in ln:
                damaged += 1
            cm = COMP_RE.search(ln)
            if cm:
                comp_full += int(cm.group(1))
                comp_incr += int(cm.group(2))
                comp_px += int(cm.group(3))
                comp_blits += int(cm.group(4))

    dt = max(time.monotonic() - t0, 0.1)
    c1 = read_proc_cpu(qemu_pid)
    cpu_pct = 100.0 * ((c1 - c0) / clk) / dt

    intervals = sorted(b-a for a, b in zip(presentations, presentations[1:]) if b >= a)
    p95 = percentile(intervals, 95)
    if name == "WIN_DRAG" and (comp_incr == 0 or not comp_px):
        raise RuntimeError("missing incremental window repaint evidence")
    print(f"[{name}] host_cpu_pct={cpu_pct:.1f} invalid_markers={damaged} "
          f"compose_p95_ms={percentile(compose, 95)} "
          f"interval_ms(p50={percentile(intervals, 50)}, p99={percentile(intervals, 99)}, "
          f"max={max(intervals, default='N/A')})", flush=True)
    rate = f"{len(presentations)/dt:.1f}" if presentations else "N/A"
    print(f"[{name}] presents/s={rate} frame_p95_ms={p95} cpu={cpu_pct:.1f}% "
          f"comp(full={comp_full}, incr={comp_incr}, px/s={int(comp_px/dt)}, blits={comp_blits}) "
          f"loop_samples={fps_list} frames={len(presentations)}", flush=True)

    if name == "TERM_SCROLL":
        print(f"[TERM_SCROLL] confirmed_scrolls={scrolled}", flush=True)
        if not scrolled or p95 == "N/A":
            raise RuntimeError("no confirmed Terminal scrolling and presentation")
    return len(presentations)/dt, p95, cpu_pct


def exercise_terminal(mon, ser, pid, directory, tag):
    """Run ls and help, then require real Terminal scrollback activity."""
    sequence = ("l", "s", "spc", "slash", "b", "i", "n", "ret", "h", "e", "l", "p", "ret")
    def send(step):
        if step < len(sequence):
            mon.sendkey(sequence[step])
    try:
        measure_phase("TERM_SCROLL", ser, pid, 12, send, 0.14)
    finally:
        mon.screendump_png(directory, f"{tag}_scroll")


def exercise_display(mon, ser, directory, tag, login):
    """Read each PCI head independently. No mirrored desktops or stale frames."""
    screen_height = 0

    def snapshot(stage, head):
        nonlocal screen_height
        name = os.path.join(directory, f"{tag}_{stage}_{head}")
        mon.cmd(f"screendump {name}.ppm {head} 0")
        ppm_to_png(name + ".ppm", name + ".png")
        with open(name + ".ppm", "rb") as stream:
            if stream.readline().strip() != b"P6":
                raise RuntimeError("Bad screen dump")
            line = stream.readline()
            while line.startswith(b"#"):
                line = stream.readline()
            width, height = map(int, line.split())
            if screen_height and height != screen_height:
                raise RuntimeError("Unexpected mode change")
            screen_height = height
            stream.readline()
            data = stream.read()
        if len(data) != width * height * 3:
            raise RuntimeError("Truncated frame")
        return data

    def pair(stage, blank=False):
        time.sleep(1.4)
        phone = snapshot(stage, "phone")
        display = snapshot(stage, "external")
        if not any(phone) or len(phone) != len(display) or phone == display:
            raise RuntimeError(f"{stage}: missing, mismatched or mirrored panels")
        if any(display) == blank:
            raise RuntimeError(f"{stage}: unexpected external output")
        print(f"{stage}: distinct outputs, external " + ("blank" if blank else "active"), flush=True)
        return phone, display

    def action(key, marker):
        ser.read_new_lines()
        if key:
            mon.sendkey(key)
        else:
            # Tap Senseless in the phone launcher with relative PS/2 motion.
            # Initial position is the center of the current framebuffer.
            dy = 71 - screen_height // 2
            for i in range(4):
                mon.mouse_move(30, dy * (i+1) // 4 - dy * i // 4)
                time.sleep(.25)
            mon.mouse_button(1)
            time.sleep(.2)
            mon.mouse_button(0)
        deadline = time.monotonic() + 20
        observed = False
        while time.monotonic() < deadline:
            for line in ser.read_new_lines():
                if marker in line:
                    observed = True
                elif observed and "[PRESENT]" in line and "full=1" in line:
                    return
            time.sleep(.05)
        raise RuntimeError("Missing action or full presentation after " + marker)

    if login:
        pair("login", True)
        return
    time.sleep(3)
    phone, idle = pair("home")
    action("meta_l-e", "[FM] surface ready")
    after, files = pair("files")
    if phone != after or files == idle:
        raise RuntimeError("Files changed the wrong head")
    action("meta_l-m", "[SL] external blank")
    pair("suspended", True)
    action(None, "[SL] external desktop active")
    restored, desktop = pair("restored")
    if restored != phone or desktop == idle:
        raise RuntimeError("Failed to restore phone and windowed desktop")
    action("meta_l-l", "[SCENE] 5")
    pair("locked", True)
    print("Senseless dual display PASS", flush=True)


def exercise_senseless(mon, ser, shot, endpoint, directory, tag, mobile=False, boot=0):
    """Exercise the real phone, package installer, broker and VNC reconnects."""
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    import senseless

    def wait_for(marker, timeout=18):
        deadline = time.monotonic() + timeout
        observed = False
        while time.monotonic() < deadline:
            for line in ser.read_new_lines():
                if marker in line:
                    observed = True
                if observed and "[PRESENT]" in line:
                    print("OK", marker, flush=True)
                    return
            time.sleep(.05)
        raise RuntimeError(f"Missing event or presentation after {marker}")

    def snap(label):
        time.sleep(.7)
        mon.screendump_png(directory, f"{tag}_{label}")

    def command(line, marker=None):
        print("M4SH", line, flush=True)
        ser.read_new_lines()
        for ch in line:
            mon.sendkey({" ": "spc", "/": "slash", "-": "minus", ".": "dot"}.get(ch, ch))
            time.sleep(.12)
        mon.sendkey("ret")
        if marker:
            wait_for(marker)
        time.sleep(.9)

    def remote_key(name, marker):
        ser.read_new_lines()
        senseless.remote(endpoint, "key", argparse.Namespace(key=name))
        wait_for(marker)

    def check_window():
        time.sleep(3)
        snap("launched")
        with open(ser.path, errors="replace") as log:
            data = log.read().split("[CALC] surface ready")[-1]
            if "(Calculator)" not in data or "CLIENT EXIT" in data or "reap exited client" in data:
                raise RuntimeError("Installed calculator did not retain a live window")

    senseless.remote(endpoint, "devices", None)
    shot("ctrl-alt-t", "[TERM] terminal ready", "terminal")
    if boot:
        with open(ser.path, errors="replace") as log:
            data = log.read()
        if f"PERSIST boot={boot} (disk)" not in data or (boot == 2 and "Existing YAFS found" not in data):
            raise RuntimeError("Missing persistent YAFS volume")
        if boot == 1:
            command("ccf --universal /bin/calcg -o /tmp/dual.prog")
            command("senseless install /tmp/dual.prog", "[SL] op=5 ok")
            command("senseless apps")
            snap("installed")
        else:
            command("senseless apps phone")
            snap("apps")
            command("senseless launch dual", "[CALC] surface ready")
            check_window()
            with open(ser.path, errors="replace") as log:
                launched = "launching dual (/export/apps/dual.u)" in log.read()
            if not launched:
                raise RuntimeError("Expected installed dual.u, not a built-in app")
            print("Senseless persistence PASS", flush=True)
        return
    if not mobile:
        command("clip set senseless")
        command("senseless status", "[SL] op=1 ok")
        command("tweak-chain inspect", "[SL] op=6 rejected")
    mon.sendkey("meta_l-shift-s")
    wait_for("[SL] debug on")
    if mobile:
        command("tweak-chain tap 9999 0", "[SL] op=8 rejected")
        command("tweak-chain tap 400 150", "[SL] op=8 ok")
    else:
        command("tweak-chain inspect", "[SL] op=6 ok")
        snap("status")
        command("tweak-chain key apps", "[SL] op=7 ok")
        remote_key("back", "[SCENE] 0")
    command("tweak-chain disconnect", "[SL] op=9 ok")
    if mobile:
        command("tweak-chain inspect", "[SL] op=6 rejected")
        snap("checks")
    command("ccf --universal /bin/calcg -o /tmp/dual.prog")
    command("senseless install /tmp/dual.prog", "[SL] op=5 ok")
    command("ccf -prog /bin/calcg -o /tmp/desk.prog")
    command("pkgmgr --senseless /tmp/desk.prog", "[SL] op=5 ok")
    if not mobile:
        command("senseless install /tmp/desk.prog")
        command("senseless apps")
        command("senseless apps phone")
        snap("catalog")
    command("senseless phone", "[SL] op=2 ok")
    time.sleep(3)
    snap("phone")
    if mobile:
        # 800x600 PS/2 fixture starts at screen center. Send small deltas
        # so each fits in one packet, then tap page two and the first app.
        def click(deltas):
            for dx, dy in deltas:
                mon.mouse_move(dx, dy)
                time.sleep(.25)
            mon.mouse_button(1)
            time.sleep(.2)
            mon.mouse_button(0)
            time.sleep(1)

        click([(16, 96), (0, 96)])
        snap("page")
        click([(-75, -90), (-75, -90), (0, -90), (0, -90)])
        wait_for("[CALC] surface ready")
        with open(ser.path, errors="replace") as log:
            if "[SPRACH] mobile tap: dual" not in log.read():
                raise RuntimeError("Phone did not select the universal package")
    else:
        remote_key("phone", "form_factor: desktop")
        command("clip get")
        snap("resumed")
        command("senseless launch dual", "[CALC] surface ready")
    check_window()
    print("Senseless PASS", flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--tag", default="run")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--login-only", action="store_true")
    mode.add_argument("--smoke", action="store_true")
    mode.add_argument("--gallery", action="store_true")
    mode.add_argument("--terminal-only", action="store_true")
    mode.add_argument("--senseless", action="store_true")
    mode.add_argument("--senseless-persist", action="store_true", help="install, reboot and launch on a temporary ATA disk")
    mode.add_argument("--senseless-mobile", action="store_true", help="800x600 phone touch fixture")
    mode.add_argument("--focus-only", action="store_true")
    mode.add_argument("--lock-only", action="store_true")
    mode.add_argument("--switch-count", type=int, default=0)
    mode.add_argument("--idle-only", action="store_true")
    mode.add_argument("--drag-gate", action="store_true")
    mode.add_argument("--profile", action="store_true", help="sample idle CPU and Files drag")
    ap.add_argument("--dual-display", action="store_true", help="check phone and external scanouts")
    ap.add_argument("--seconds", type=float, default=8)
    args = ap.parse_args()
    if args.switch_count < 0:
        ap.error("negative switch count")
    if not math.isfinite(args.seconds) or args.seconds <= 0 or args.ram < 2048:
        ap.error("positive duration and at least 2048 MiB required")
    if not re.fullmatch(r"[A-Za-z0-9_-]+", args.tag):
        ap.error("invalid tag")

    os.makedirs(args.out_dir, exist_ok=True)
    if args.senseless_persist:
        with tempfile.TemporaryDirectory(prefix="m4k-storage-") as directory:
            disk = os.path.abspath(os.path.join(directory, "phone.img"))
            mkdisk = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "mkdisk.sh")
            subprocess.run(["bash", mkdisk, "--out", disk], check=True)
            tag = args.tag
            for boot in (1, 2):
                args.tag = f"{tag}_boot{boot}"
                run_vm(args, disk, boot)
    else:
        run_vm(args)


def run_vm(args, disk=None, boot=0):
    tmp_dir = tempfile.mkdtemp(prefix="m4k-bench-")
    ser_log = os.path.join(tmp_dir, f"{args.tag}_serial.log")
    mon_sock = os.path.join(tmp_dir, "monitor.sock")
    cmd = [
        "qemu-system-i386", "-accel", "tcg", "-smp", "1", "-m", str(args.ram),
        "-vga", "std", "-rtc", "base=2026-12-29T12:00:00,clock=vm",
        "-cdrom", args.iso,
        "-serial", f"file:{ser_log}",
        "-monitor", f"unix:{mon_sock},server,nowait",
        "-display", "none",
        "-no-reboot",
    ]
    if args.dual_display:
        sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        import senseless
        i = cmd.index("-vga")
        del cmd[i:i+2]
        cmd += senseless.display_args(os.path.join(tmp_dir, "phone.sock"),
                                      os.path.join(tmp_dir, "external.sock"))
    elif args.senseless or args.senseless_mobile or boot:
        endpoint = os.path.join(tmp_dir, "m4kk1-Senseless.sock")
        cmd += ["-name", "m4kk1 Senseless", "-vnc", "unix:" + endpoint]
    if disk:
        cmd += ["-boot", "d", "-drive", "file=" + disk.replace(",", ",,") + ",format=raw,if=ide,index=0"]
    print("QEMU CMD:", " ".join(cmd), flush=True)
    qemu = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    try:
        deadline = time.monotonic() + 20
        # A UNIX socket exists between bind() and listen(). Wait for
        # the monitor greeting, not just the file in the directory.
        while True:
            if qemu.poll() is not None:
                raise RuntimeError(f"QEMU exited before monitor setup ({qemu.returncode})")
            try:
                mon = Mon(mon_sock)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                if time.monotonic() > deadline:
                    raise RuntimeError("QEMU monitor did not accept a connection")
                time.sleep(0.1)

        ser = SerialTail(ser_log)
        boot_timeout = 180 if disk else 60
        t0 = time.monotonic()
        booted = False
        beacon = "Login form drawn" if args.login_only else "Entering main loop"
        while time.monotonic() - t0 < boot_timeout:
            for ln in ser.read_new_lines():
                if beacon in ln:
                    booted = True
                    break
            if booted:
                break
            time.sleep(0.25)
        if not booted:
            print(f"FAIL: no {beacon} within {boot_timeout}s", flush=True)
            sys.exit(1)
        print(f"BOOT: OK in {time.monotonic() - t0:.1f}s", flush=True)
        def shot(key, state, name):
            checked_shot(mon, ser, tmp_dir, args.tag, key, state, name)

        if args.dual_display:
            exercise_display(mon, ser, tmp_dir, args.tag, args.login_only)
            return
        if args.login_only:
            mon.screendump_png(tmp_dir, f"{args.tag}_login")
            return
        time.sleep(4.5)
        if args.gallery:
            # Wait for the boot toast to expire before comparing wallpaper.
            time.sleep(4)
        mon.screendump_png(tmp_dir, f"{args.tag}_idle")
        if args.idle_only:
            samples = [measure_phase("IDLE", ser, qemu.pid, args.seconds)[2] for _ in range(2)]
            print(f"{args.tag} RESULT: avg {sum(samples)/2:.1f}% host CPU over idle desktop")
            return
        if args.lock_only:
            shot("meta_l-l", "[SCENE] 5", "lock")
            return
        if args.senseless or args.senseless_mobile or boot:
            exercise_senseless(mon, ser, shot, endpoint, tmp_dir, args.tag, args.senseless_mobile, boot)
            return
        if args.focus_only:
            shot("meta_l-e", "[FM] surface ready", "files")
            shot("ctrl-alt-t", "[TERM] terminal ready", "terminal")
            shot("alt-tab", "Alt+Tab (bottom pill): entry 0/2", "focus_files")
            shot("alt-tab", "Alt+Tab (bottom pill): entry 1/2", "focus_terminal")
            shot("meta_l-n", "[SCENE] 8", "panel")
            shot("esc", "[SCENE] 0", "dismiss")
            exercise_terminal(mon, ser, qemu.pid, tmp_dir, args.tag)
            return
        if args.terminal_only:
            shot("ctrl-alt-t", "[TERM] terminal ready", "terminal")
            measure_phase("TERM_IDLE", ser, qemu.pid, 6.0)
            exercise_terminal(mon, ser, qemu.pid, tmp_dir, args.tag)
            return
        if args.gallery:
            shot("meta_l-shift-u", "[SCENE] 10", "dark_idle")
            shot("meta_l-shift-u", "[SCENE] 0", "light_idle")
        if not (args.smoke or args.gallery or args.switch_count or args.drag_gate):
            measure_phase("IDLE", ser, qemu.pid, args.seconds)
        shot("meta_l-e", "[FM] surface ready", "files")
        if args.switch_count > 0:
            stress_switch(mon, ser, args.switch_count)
            mon.screendump_png(tmp_dir, f"{args.tag}_last")
            return
        if args.smoke:
            return
        if args.gallery:
            shot("meta_l-n", "[SCENE] 8", "control_notify")
            mon.sendkey("esc")
            time.sleep(0.6)
            shot("meta_l-shift-u", "[SCENE] 10", "dark_files")
            shot("meta_l-n", "[SCENE] 18", "dark_control")
            mon.sendkey("esc")
            time.sleep(0.6)
            shot("meta_l-r", "[SCENE] 11", "launchpad")
            return

        # Window drag on Files titlebar
        # Avoid oversized PS/2 packets. Walk to the origin in small steps.
        for _ in range(7):
            mon.mouse_move(-110, -100)
            time.sleep(0.025)
        time.sleep(0.12)
        mon.mouse_move(100, 31)
        time.sleep(0.04)
        mon.mouse_move(100, 31)
        time.sleep(0.12)
        ser.read_new_lines()
        mon.mouse_button(1)
        deadline = time.monotonic() + 3
        while not any("[SPRACH] CLIENT DRAG START" in l for l in ser.read_new_lines()):
            if time.monotonic() > deadline:
                raise RuntimeError("Files did not enter titlebar drag")
            time.sleep(0.01)

        def drag_act(step):
            dx = 14 if (step % 6) < 3 else -14
            dy = 5 if (step % 4) < 2 else -5
            mon.mouse_move(dx, dy)

        time.sleep(0.15)
        try:
            rate, p95, _ = measure_phase("WIN_DRAG", ser, qemu.pid, args.seconds,
                                         drag_act, 1/60)
        finally:
            mon.mouse_button(0)
        if args.profile:
            if p95 == "N/A":
                raise RuntimeError("no usable drag intervals")
            return
        if args.drag_gate:
            if rate < 20 or p95 == "N/A" or p95 > 50:
                raise SystemExit("RESULT: FAIL (drag requires 20 presents/s and P95 <= 50 ms)")
            print("RESULT: PASS")
            return

        def switch_act(step):
            mon.sendkey(("alt-tab", "esc", "meta_l-tab", "esc", "meta_l-spc", "esc")[step % 6])

        for key, scene, name in (("alt-tab", 7, "alttab"), ("meta_l-tab", 2, "coverflow"),
                                 ("meta_l-spc", 3, "overview"), ("meta_l-n", 8, "control_notify"),
                                 ("meta_l-m", 9, "mobile")):
            shot(key, f"[SCENE] {scene}", name)
            mon.sendkey(key if scene == 9 else "esc")
            time.sleep(0.5)
        shot("meta_l-shift-u", "[SCENE] 10", "dark_files")
        shot("meta_l-n", "[SCENE] 18", "dark_control")
        mon.sendkey("esc")
        time.sleep(0.5)
        shot("meta_l-shift-u", "[SCENE] 0", "light_files")
        measure_phase("WIN_SWITCH", ser, qemu.pid, 8.0, switch_act)
        mon.sendkey("esc")
        time.sleep(0.5)
        shot("ctrl-alt-t", "[TERM] terminal ready", "terminal")

        exercise_terminal(mon, ser, qemu.pid, tmp_dir, args.tag)
    finally:
        qemu.kill()
        qemu.wait()
        for fn in os.listdir(tmp_dir):
            if fn.endswith((".png", ".log")):
                shutil.copyfile(os.path.join(tmp_dir, fn), os.path.join(args.out_dir, fn))
        shutil.rmtree(tmp_dir)


if __name__ == "__main__":
    main()
