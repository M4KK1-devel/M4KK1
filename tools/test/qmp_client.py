#!/usr/bin/env python3
"""QMP client for M4KK1 interactive verification.

Usage:
  qmp_client.py <socket> wait-text <pattern> <timeout_s>   (echoes serial? no — just sleep-wait, pattern check done by caller)
  qmp_client.py <socket> key <chord>          e.g. key ctrl-alt-t
  qmp_client.py <socket> type <text>          types text with press/release per char
  qmp_client.py <socket> mouse-move <dx> <dy>
  qmp_client.py <socket> mouse-click          (btn left press+release at current pos)
  qmp_client.py <socket> screendump <path.ppm>

Connects to a QEMU unix-socket QMP, negotiates capabilities, sends the
command, prints replies, exits.
"""
import json
import socket
import sys
import time


class QMP:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(path)
        self.f = self.s.makefile("rw", encoding="utf-8", newline="\n")
        # greeting
        self.read_msg()

    def read_msg(self, timeout=5.0):
        self.s.settimeout(timeout)
        line = self.f.readline()
        if not line:
            return None
        try:
            return json.loads(line)
        except ValueError:
            return {"raw": line}

    def cmd(self, execute, arguments=None):
        obj = {"execute": execute}
        if arguments is not None:
            obj["arguments"] = arguments
        self.f.write(json.dumps(obj) + "\n")
        self.f.flush()
        # skip events until we get the command reply
        while True:
            r = self.read_msg()
            if r is None:
                return {"error": "no reply"}
            if "return" in r or "error" in r:
                return r

    def key_events(self, keys, down):
        # QEMU >= 6: key must be a QKeyCode object, not a bare string
        return [{"type": "key",
                 "data": {"key": {"type": "qcode", "data": k},
                          "down": down}}
                for k in keys]

    def chord(self, chord):
        keys = chord.split("-")
        ev = self.key_events(keys, True) + self.key_events(list(reversed(keys)), False)
        return self.cmd("input-send-event", {"events": ev})

    def chord_slow(self, chord, gap=0.15):
        """Same chord, paced event by event.

        The guest samples keyboard modifier state when the CONSUMER pops
        the event, not when the IRQ lands (see
        mkrn_keyboard_get_modifiers()).  A single batched
        input-send-event therefore delivers Ctrl+Q with modifiers == 0:
        by the time the WM reads the 'q' event, the ctrl up has already
        been processed.  Pacing the four events lets the guest drain the
        queue in between, which is what a human typist does naturally.
        """
        keys = chord.split("-")
        for k in keys:
            self.cmd("input-send-event",
                     {"events": self.key_events([k], True)})
            time.sleep(gap)
        for k in reversed(keys):
            self.cmd("input-send-event",
                     {"events": self.key_events([k], False)})
            time.sleep(gap)
        return {"return": "ok"}

    # Characters that need Shift or a non-obvious qcode.  The old
    # implementation only knew spc/ret/slash/minus/dot, so an underscore
    # was silently dropped: `uikit_demo` arrived as `uikitdemo` and every
    # probe that typed a filename with '_' tested the wrong path.
    _SHIFTED = {
        "_": "minus", "+": "equal", ":": "semicolon", '"': "apostrophe",
        "~": "grave_accent", "!": "1", "@": "2", "#": "3", "$": "4",
        "%": "5", "^": "6", "&": "7", "*": "8", "(": "9", ")": "0",
        "{": "bracket_left", "}": "bracket_right", "|": "backslash",
        "<": "comma", ">": "dot", "?": "slash",
    }
    _PLAIN = {
        " ": "spc", "\n": "ret", "/": "slash", "-": "minus", ".": "dot",
        ",": "comma", ";": "semicolon", "'": "apostrophe",
        "[": "bracket_left", "]": "bracket_right", "\\": "backslash",
        "=": "equal", "`": "grave_accent", "\t": "tab",
    }

    def type_text(self, text):
        for ch in text:
            shift = ch.isupper()
            if ch in self._SHIFTED:
                key = self._SHIFTED[ch]
                shift = True
            elif ch in self._PLAIN:
                key = self._PLAIN[ch]
            else:
                key = ch.lower()
            down = [{"type": "key",
                     "data": {"key": {"type": "qcode", "data": key},
                              "down": True}}]
            up = [{"type": "key",
                   "data": {"key": {"type": "qcode", "data": key},
                            "down": False}}]
            if shift:
                down.insert(0, {"type": "key",
                                "data": {"key": {"type": "qcode", "data": "shift"},
                                         "down": True}})
                up.append({"type": "key",
                           "data": {"key": {"type": "qcode", "data": "shift"},
                                    "down": False}})
            self.cmd("input-send-event", {"events": down})
            time.sleep(0.03)
            self.cmd("input-send-event", {"events": up})
            time.sleep(0.08)

    def mouse_move(self, dx, dy):
        ev = [{"type": "rel", "data": {"axis": "x", "value": dx}},
              {"type": "rel", "data": {"axis": "y", "value": dy}}]
        return self.cmd("input-send-event", {"events": ev})

    def mouse_click(self):
        dn = [{"type": "btn", "data": {"down": True, "button": "left"}}]
        up = [{"type": "btn", "data": {"down": False, "button": "left"}}]
        r1 = self.cmd("input-send-event", {"events": dn})
        time.sleep(0.1)
        r2 = self.cmd("input-send-event", {"events": up})
        return r1, r2


def main():
    sock = sys.argv[1]
    action = sys.argv[2]
    q = QMP(sock)
    q.cmd("qmp_capabilities")
    if action == "key":
        print(q.chord(sys.argv[3]))
    elif action == "type":
        q.type_text(sys.argv[3])
        print("typed")
    elif action == "mouse-move":
        print(q.mouse_move(int(sys.argv[3]), int(sys.argv[4])))
    elif action == "mouse-click":
        print(q.mouse_click())
    elif action == "screendump":
        print(q.cmd("screendump", {"filename": sys.argv[3]}))
    else:
        print("unknown action")
        sys.exit(1)


if __name__ == "__main__":
    main()
