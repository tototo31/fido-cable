"""CTAP over the ST25R cap through the C++ Unix-socket proxy.

The Python helper cannot share the cap SPI bus. The C++ app keeps the
ST25R session and serves CTAP CBOR on FIDO_ST25R_SOCK. The .call() shape
matches CtapHidDevice so Ctap2 and ClientPin can talk to the card.
"""

from __future__ import annotations

import os
import socket
import struct

# CTAPHID CBOR. Ctap2.send_cbor() always uses this command byte.
CTAPHID_CBOR = 0x10
# fido2.hid.CAPABILITY.CBOR. Ctap2 refuses a device without this bit.
CAPABILITY_CBOR = 4
MAX_RESPONSE_BYTES = 65536


class CtapSt25rDevice:
    """NFC FIDO card reached through the app's ST25R CTAP proxy."""

    def __init__(self, path: str):
        if not path:
            raise OSError("empty ST25R socket")
        self.path = path
        self._sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            self._sock.connect(path)
        except OSError as exc:
            self.close()
            raise OSError(f"ST25R proxy unavailable: {exc}") from exc

    def close(self) -> None:
        sock = getattr(self, "_sock", None)
        self._sock = None
        if sock is not None:
            try:
                sock.close()
            except OSError:
                pass

    @property
    def capabilities(self) -> int:
        return CAPABILITY_CBOR

    def call(self, cmd, data=b"", event=None, on_keepalive=None):
        del event
        if int(cmd) != CTAPHID_CBOR:
            raise OSError("unsupported CTAP command")
        if on_keepalive is not None:
            on_keepalive(1)
        return self._cbor(bytes(data or b""))

    def _recv_exact(self, size: int) -> bytes:
        if self._sock is None:
            raise OSError("device not open")
        chunks = bytearray()
        while len(chunks) < size:
            piece = self._sock.recv(size - len(chunks))
            if not piece:
                raise OSError("ST25R proxy closed")
            chunks.extend(piece)
        return bytes(chunks)

    def _cbor(self, request: bytes) -> bytes:
        if self._sock is None:
            raise OSError("device not open")
        if not request:
            raise OSError("empty CTAP request")
        if len(request) > MAX_RESPONSE_BYTES:
            raise OSError("CTAP request too large")
        self._sock.sendall(struct.pack(">I", len(request)) + request)
        header = self._recv_exact(8)
        status, length = struct.unpack(">II", header)
        if length > MAX_RESPONSE_BYTES:
            raise OSError("CTAP response too large")
        body = self._recv_exact(length) if length else b""
        if status != 0:
            text = body.decode("utf-8", "replace").strip()
            raise OSError(text or "ST25R CTAP failed")
        if not body:
            raise OSError("empty CTAP response")
        return body


def open_st25r_device(path: str | None = None) -> CtapSt25rDevice:
    sock = (path or os.environ.get("FIDO_ST25R_SOCK", "")).strip()
    return CtapSt25rDevice(sock)
