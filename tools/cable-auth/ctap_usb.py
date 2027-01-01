import os
import sys

from fido2.hid import CtapHidDevice


def select_usb_device():
    st25r_sock = os.environ.get("FIDO_ST25R_SOCK", "").strip()
    if st25r_sock:
        from ctap_st25r import open_st25r_device

        try:
            device = open_st25r_device(st25r_sock)
        except Exception as exc:
            print(f"No ST25R CTAP device found: {exc}")
            sys.exit(1)
        print("Relaying CTAP messages to ST25R cap card")
        return device

    reader = os.environ.get("FIDO_PCSC_READER", "").strip()
    if reader:
        from ctap_pcsc import open_pcsc_device

        try:
            device = open_pcsc_device(reader)
        except Exception as exc:
            print(f"No PC/SC CTAP device found: {exc}")
            sys.exit(1)
        print(f"Relaying CTAP messages to PC/SC reader: {reader}")
        return device

    preferred = os.environ.get("FIDO_USB_PATH", "").strip()
    devices = list(CtapHidDevice.list_devices())
    if not devices:
        print("No USB CTAP device found.")
        sys.exit(1)

    chosen = None
    if preferred:
        for d in devices:
            # fido2 exposes descriptor path via .descriptor.path on Linux.
            path = getattr(getattr(d, "descriptor", None), "path", None) or str(d)
            if preferred in path or path == preferred:
                chosen = d
                break

    if chosen is None:
        chosen = devices[0]

    for extra in devices:
        if extra is not chosen:
            try:
                extra.close()
            except Exception:
                pass

    print(f"Relaying CTAP messages to USB device: {chosen}")
    return chosen
