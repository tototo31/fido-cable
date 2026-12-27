"""CTAP over PC/SC for an NFC FIDO card.

Uses libpcsclite through ctypes. python-fido2's PC/SC device needs pyscard,
which this package does not ship. The .call() shape matches CtapHidDevice so
Ctap2 and ClientPin can talk to the card.
"""

from __future__ import annotations

import ctypes
import time

# CTAPHID CBOR. Ctap2.send_cbor() always uses this command byte.
CTAPHID_CBOR = 0x10
# fido2.hid.CAPABILITY.CBOR. Ctap2 refuses a device without this bit.
CAPABILITY_CBOR = 4

FIDO_AID = bytes([0xA0, 0x00, 0x00, 0x06, 0x47, 0x2F, 0x00, 0x01])
SHORT_APDU_CHUNK = 250
SW_SUCCESS = 0x9000
SW_UPDATE = 0x9100
SW1_MORE_DATA = 0x61
CBOR_TIMEOUT_S = 30.0
GETRESPONSE_POLL_S = 0.1
MAX_RESPONSE_BYTES = 65536

SCOPE_SYSTEM = 2
SHARE_SHARED = 2
PROTOCOL_T0 = 0x0001
PROTOCOL_T1 = 0x0002
LEAVE_CARD = 0

S_SUCCESS = 0
E_INSUFFICIENT_BUFFER = 0x80100008
E_NO_SERVICE = 0x8010001D
E_SERVICE_STOPPED = 0x8010001E
E_NO_READERS_AVAILABLE = 0x8010002E
E_SHARING_VIOLATION = 0x8010000B
E_NO_SMARTCARD = 0x8010000C
E_PROTO_MISMATCH = 0x8010000F
W_UNRESPONSIVE_CARD = 0x80100066
W_UNPOWERED_CARD = 0x80100067
W_REMOVED_CARD = 0x80100069

# Linux pcsc-lite: LONG and DWORD match pointer width.
LONG = ctypes.c_long
DWORD = ctypes.c_ulong
CONTEXT = LONG
HANDLE = LONG


class SCardIORequest(ctypes.Structure):
    _fields_ = [
        ("dwProtocol", DWORD),
        ("cbPciLength", DWORD),
    ]


def _u32(code: int) -> int:
    return int(code) & 0xFFFFFFFF


def _pcsc_error_text(code: int) -> str:
    value = _u32(code)
    if value in (E_NO_SERVICE, E_SERVICE_STOPPED):
        return "PC/SC daemon down"
    if value in (E_NO_SMARTCARD, W_REMOVED_CARD):
        return "no card"
    if value in (W_UNRESPONSIVE_CARD, W_UNPOWERED_CARD):
        return "card mute"
    if value == E_SHARING_VIOLATION:
        return "busy"
    if value == E_PROTO_MISMATCH:
        return "no T=0/T=1"
    if value == E_NO_READERS_AVAILABLE:
        return "no readers"
    return f"PC/SC error 0x{value:08x}"


def _load_pcsclite():
    lib = ctypes.CDLL("libpcsclite.so.1")
    lib.SCardEstablishContext.argtypes = [
        DWORD,
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.POINTER(CONTEXT),
    ]
    lib.SCardEstablishContext.restype = LONG
    lib.SCardReleaseContext.argtypes = [CONTEXT]
    lib.SCardReleaseContext.restype = LONG
    lib.SCardConnect.argtypes = [
        CONTEXT,
        ctypes.c_char_p,
        DWORD,
        DWORD,
        ctypes.POINTER(HANDLE),
        ctypes.POINTER(DWORD),
    ]
    lib.SCardConnect.restype = LONG
    lib.SCardDisconnect.argtypes = [HANDLE, DWORD]
    lib.SCardDisconnect.restype = LONG
    lib.SCardTransmit.argtypes = [
        HANDLE,
        ctypes.POINTER(SCardIORequest),
        ctypes.POINTER(ctypes.c_ubyte),
        DWORD,
        ctypes.POINTER(SCardIORequest),
        ctypes.POINTER(ctypes.c_ubyte),
        ctypes.POINTER(DWORD),
    ]
    lib.SCardTransmit.restype = LONG
    return lib


_LIB = None


def _pcsclite():
    global _LIB
    if _LIB is None:
        _LIB = _load_pcsclite()
    return _LIB


class CtapPcscDevice:
    """NFC FIDO card opened by PC/SC reader name."""

    def __init__(self, reader: str):
        if not reader:
            raise OSError("empty PC/SC reader")
        self.reader = reader
        self._lib = _pcsclite()
        self._context = CONTEXT(0)
        self._card = HANDLE(0)
        self._protocol = DWORD(0)
        self._context_open = False
        self._card_open = False
        self._connect()
        try:
            self._select_fido()
        except Exception:
            self.close()
            raise

    def close(self) -> None:
        if self._card_open:
            self._lib.SCardDisconnect(self._card, LEAVE_CARD)
        if self._context_open:
            self._lib.SCardReleaseContext(self._context)
        self._card = HANDLE(0)
        self._context = CONTEXT(0)
        self._protocol = DWORD(0)
        self._card_open = False
        self._context_open = False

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

    def _connect(self) -> None:
        rc = self._lib.SCardEstablishContext(
            SCOPE_SYSTEM, None, None, ctypes.byref(self._context)
        )
        if _u32(rc) != S_SUCCESS:
            raise OSError(_pcsc_error_text(rc))
        self._context_open = True

        rc = self._lib.SCardConnect(
            self._context,
            self.reader.encode("utf-8"),
            SHARE_SHARED,
            PROTOCOL_T0 | PROTOCOL_T1,
            ctypes.byref(self._card),
            ctypes.byref(self._protocol),
        )
        if _u32(rc) != S_SUCCESS or self._card.value == 0:
            self.close()
            raise OSError(_pcsc_error_text(rc))
        self._card_open = True

    def _transmit(self, send: bytes) -> bytes:
        if not self._card_open:
            raise OSError("device not open")
        send_pci = SCardIORequest(self._protocol.value, ctypes.sizeof(SCardIORequest))
        recv_pci = SCardIORequest()
        recv_len = DWORD(4096)
        recv_buf = (ctypes.c_ubyte * recv_len.value)()
        send_buf = (ctypes.c_ubyte * len(send)).from_buffer_copy(send)
        rc = self._lib.SCardTransmit(
            self._card,
            ctypes.byref(send_pci),
            send_buf,
            len(send),
            ctypes.byref(recv_pci),
            recv_buf,
            ctypes.byref(recv_len),
        )
        if _u32(rc) == E_INSUFFICIENT_BUFFER and 0 < recv_len.value <= MAX_RESPONSE_BYTES:
            recv_buf = (ctypes.c_ubyte * recv_len.value)()
            rc = self._lib.SCardTransmit(
                self._card,
                ctypes.byref(send_pci),
                send_buf,
                len(send),
                ctypes.byref(recv_pci),
                recv_buf,
                ctypes.byref(recv_len),
            )
        if _u32(rc) != S_SUCCESS:
            raise OSError(_pcsc_error_text(rc))
        if recv_len.value < 2:
            raise OSError("short APDU response")
        return bytes(recv_buf[: recv_len.value])

    def _exchange_apdu(
        self,
        cla: int,
        ins: int,
        p1: int,
        p2: int,
        data: bytes,
        with_le: bool,
    ) -> tuple[bytes, int]:
        offset = 0
        while len(data) - offset > SHORT_APDU_CHUNK:
            chunk = data[offset : offset + SHORT_APDU_CHUNK]
            apdu = bytes([cla | 0x10, ins, p1, p2, SHORT_APDU_CHUNK]) + chunk
            raw = self._transmit(apdu)
            sw = (raw[-2] << 8) | raw[-1]
            if sw != SW_SUCCESS:
                raise OSError(f"APDU failed SW={sw:04X}")
            offset += SHORT_APDU_CHUNK

        last = data[offset:]
        apdu = bytearray([cla, ins, p1, p2])
        if last:
            apdu.append(len(last))
            apdu.extend(last)
        if with_le:
            apdu.append(0x00)
        raw = self._transmit(bytes(apdu))

        response = bytearray()
        while True:
            sw = (raw[-2] << 8) | raw[-1]
            response.extend(raw[:-2])
            if len(response) > MAX_RESPONSE_BYTES:
                raise OSError("APDU response too large")
            if (sw >> 8) != SW1_MORE_DATA:
                return bytes(response), sw
            le = sw & 0xFF
            raw = self._transmit(bytes([0x00, 0xC0, 0x00, 0x00, le]))

    def _select_fido(self) -> None:
        response, sw = self._exchange_apdu(0x00, 0xA4, 0x04, 0x00, FIDO_AID, False)
        del response
        if sw == 0x6C00 or (sw >> 8) == 0x6C:
            le = sw & 0xFF
            apdu = bytes([0x00, 0xA4, 0x04, 0x00, len(FIDO_AID)]) + FIDO_AID + bytes([le])
            raw = self._transmit(apdu)
            sw = (raw[-2] << 8) | raw[-1]
            while (sw >> 8) == SW1_MORE_DATA:
                more_le = sw & 0xFF
                raw = self._transmit(bytes([0x00, 0xC0, 0x00, 0x00, more_le]))
                sw = (raw[-2] << 8) | raw[-1]
        if sw != SW_SUCCESS:
            if sw == 0x6A82:
                raise OSError("FIDO applet not found")
            raise OSError(f"APDU failed SW={sw:04X}")

    def _cbor(self, request: bytes) -> bytes:
        if not self._card_open:
            raise OSError("device not open")
        if not request:
            raise OSError("empty CTAP request")

        deadline = time.monotonic() + CBOR_TIMEOUT_S
        response, sw = self._exchange_apdu(0x80, 0x10, 0x80, 0x00, request, True)
        waited = False
        while sw == SW_UPDATE:
            if time.monotonic() >= deadline:
                raise OSError("CTAP NFC receive timeout")
            if waited:
                time.sleep(GETRESPONSE_POLL_S)
            waited = True
            response, sw = self._exchange_apdu(0x80, 0x11, 0x00, 0x00, b"", True)
        if sw != SW_SUCCESS:
            raise OSError(f"APDU failed SW={sw:04X}")
        if not response:
            raise OSError("empty CTAP response")
        return response


def open_pcsc_device(reader: str) -> CtapPcscDevice:
    return CtapPcscDevice(reader)
