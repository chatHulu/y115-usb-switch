"""Evaluate one CDC STATUS line offline. Never opens a port or sends commands."""
import argparse
import json
import re
import sys


def verify(line, requested):
    modes = {"OFF": ("0","0","0"), "CHG": ("1","0","5"), "DATA": ("1","1","5")}
    en, sel, phase = modes[requested]
    wanted = dict(mode=requested, target=requested, saved=requested, en=en,
                  sel=sel, phase=phase, busy="0", ctl="MCU", conflict="0", usb_cfg="1")
    if len(line) > 4096:
        raise ValueError("oversized input")
    parts = line.removesuffix("\n").removesuffix("\r").split(" ")
    if parts[:2] != ["OK","STATUS"]:
        raise ValueError("expected one OK STATUS reply")
    fields = {}
    for part in parts[2:]:
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*=[a-zA-Z0-9_./:+-]+", part):
            raise ValueError("malformed field")
        k, v = part.split("=")
        if k in fields:
            raise ValueError("duplicate field: " + k)
        fields[k] = v
    errors = sorted(k for k, expected in wanted.items() if fields.get(k) != expected)
    return dict(control_ok=not errors, mismatches=errors, requested=requested,
                aux_verified=False, contacts_verified=False, data_verified=False)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("requested", choices=["OFF","DATA","CHG"])
    args = p.parse_args()
    try:
        result = verify(sys.stdin.read(4097), args.requested)
    except ValueError as exc:
        p.error(str(exc))
    print(json.dumps(result, sort_keys=True))
    sys.exit(0 if result["control_ok"] else 1)
