import os
import sys

from fido2.hid import CtapHidDevice


def select_usb_device():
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
