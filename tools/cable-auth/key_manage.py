#!/usr/bin/env python3
"""One-shot CTAP PIN management for a selected hidraw key, PC/SC reader, or ST25R cap.

PIN bytes arrive on stdin, never on the command line:
  retries
  set     stdin: new PIN\\n
  change  stdin: current PIN\\nnew PIN\\n

Prints one line: "OK", "OK <retries>", or "ERR 0xNN".
"""

import os
import re
import sys

try:
    from fido2.ctap import CtapError
    from fido2.ctap2 import Ctap2
    from fido2.ctap2.pin import ClientPin
    from fido2.hid import CtapHidDevice
except Exception as exc:
    CtapError = Exception
    Ctap2 = None
    ClientPin = None
    CtapHidDevice = None
    _FIDO2_IMPORT_ERROR = str(exc).strip().splitlines()[0][:80] if str(exc).strip() else "python-fido2 missing"
else:
    _FIDO2_IMPORT_ERROR = ""


def _path_of(device) -> str:
    raw = getattr(getattr(device, "descriptor", None), "path", None)
    if isinstance(raw, bytes):
        return raw.decode("utf-8", "replace")
    return str(raw or "")


def _open_key(preferred: str):
    devices = list(CtapHidDevice.list_devices())
    chosen = None
    for device in devices:
        if _path_of(device) == preferred:
            chosen = device
            break
    for extra in devices:
        if extra is not chosen:
            try:
                extra.close()
            except Exception:
                pass
    if chosen is None:
        print("ERR No USB key at that path")
        sys.exit(1)
    return chosen


def _retries_value(value) -> int:
    if isinstance(value, tuple):
        value = value[0]
    return int(value)


def _short_error(exc: BaseException, secrets: list[str]) -> str:
    text = str(exc).strip()
    if not text:
        text = type(exc).__name__
    text = text.splitlines()[0]
    for secret in secrets:
        if secret:
            text = text.replace(secret, "")
    text = " ".join(text.split())
    if not text:
        text = type(exc).__name__
    return text[:80]


def main() -> None:
    if len(sys.argv) != 2 or sys.argv[1] not in ("retries", "set", "change"):
        print("ERR command")
        sys.exit(2)
    action = sys.argv[1]
    st25r_sock = os.environ.get("FIDO_ST25R_SOCK", "").strip()
    reader = os.environ.get("FIDO_PCSC_READER", "").strip()
    preferred = os.environ.get("FIDO_USB_PATH", "").strip()
    if not st25r_sock and not reader and not re.fullmatch(r"/dev/hidraw[0-9]+", preferred):
        print("ERR path")
        sys.exit(2)
    if Ctap2 is None or (not st25r_sock and not reader and CtapHidDevice is None):
        print(f"ERR {_FIDO2_IMPORT_ERROR or 'python-fido2 missing'}")
        sys.exit(1)

    device = None
    lines: list[str] = []
    try:
        if st25r_sock:
            from ctap_st25r import open_st25r_device

            device = open_st25r_device(st25r_sock)
        elif reader:
            from ctap_pcsc import open_pcsc_device

            device = open_pcsc_device(reader)
        else:
            device = _open_key(preferred)
        ctap = Ctap2(device)
        client = ClientPin(ctap)
        if action == "retries":
            print(f"OK {_retries_value(client.get_pin_retries())}")
            return
        lines = sys.stdin.read().splitlines()
        if action == "set":
            if len(lines) < 1 or not lines[0]:
                print("ERR pin")
                sys.exit(2)
            client.set_pin(lines[0])
            print("OK")
            return
        if len(lines) < 2 or not lines[0] or not lines[1]:
            print("ERR pin")
            sys.exit(2)
        client.change_pin(lines[0], lines[1])
        print("OK")
    except CtapError as exc:
        print(f"ERR 0x{int(exc.code):02x}")
        sys.exit(1)
    except Exception as exc:
        print(f"ERR {_short_error(exc, lines)}")
        sys.exit(1)
    finally:
        for index in range(len(lines)):
            lines[index] = ""
        lines.clear()
        if device is not None:
            try:
                device.close()
            except Exception:
                pass


if __name__ == "__main__":
    main()
