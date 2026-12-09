#pragma once

// Minimal Linux pcsc-lite ABI for the status calls this app uses.
// Non-Apple wintypes.h defines LONG as long and DWORD as unsigned long.
// On aarch64 those are 8 bytes. Narrowing them to int32_t breaks SCARD_READERSTATE.

#include <stddef.h>

typedef unsigned long pcsc_dword;
typedef long pcsc_long;
typedef const void* pcsc_lpcvoid;
typedef const char* pcsc_lpcstr;
typedef char* pcsc_lpstr;
typedef pcsc_long pcsc_context;

constexpr pcsc_dword PCSC_SCOPE_SYSTEM = 2;
constexpr pcsc_dword PCSC_STATE_UNAWARE = 0x0000;
constexpr pcsc_dword PCSC_STATE_UNAVAILABLE = 0x0008;
constexpr pcsc_dword PCSC_STATE_EMPTY = 0x0010;
constexpr pcsc_dword PCSC_STATE_PRESENT = 0x0020;
constexpr pcsc_dword PCSC_STATE_MUTE = 0x0200;

constexpr pcsc_long PCSC_S_SUCCESS = 0;
constexpr pcsc_long PCSC_E_TIMEOUT = static_cast<pcsc_long>(0x8010000A);
constexpr pcsc_long PCSC_E_INSUFFICIENT_BUFFER = static_cast<pcsc_long>(0x80100008);
constexpr pcsc_long PCSC_E_NO_SERVICE = static_cast<pcsc_long>(0x8010001D);
constexpr pcsc_long PCSC_E_SERVICE_STOPPED = static_cast<pcsc_long>(0x8010001E);
constexpr pcsc_long PCSC_E_NO_READERS_AVAILABLE = static_cast<pcsc_long>(0x8010002E);

constexpr int PCSC_MAX_ATR_SIZE = 33;

struct pcsc_reader_state {
    const char* szReader;
    void* pvUserData;
    pcsc_dword dwCurrentState;
    pcsc_dword dwEventState;
    pcsc_dword cbAtr;
    unsigned char rgbAtr[PCSC_MAX_ATR_SIZE];
};

static_assert(sizeof(pcsc_long) == sizeof(void*), "pcsc-lite LONG matches pointer width on Linux");
static_assert(alignof(pcsc_reader_state) == alignof(void*), "reader state alignment");
static_assert(sizeof(pcsc_reader_state) == 80, "SCARD_READERSTATE is 80 bytes on LP64");

extern "C" {

pcsc_long SCardEstablishContext(pcsc_dword scope,
                                pcsc_lpcvoid reserved1,
                                pcsc_lpcvoid reserved2,
                                pcsc_context* context);
pcsc_long SCardReleaseContext(pcsc_context context);
pcsc_long SCardIsValidContext(pcsc_context context);
pcsc_long SCardListReaders(pcsc_context context,
                           pcsc_lpcstr groups,
                           pcsc_lpstr readers,
                           pcsc_dword* readers_length);
pcsc_long SCardGetStatusChange(pcsc_context context,
                               pcsc_dword timeout,
                               pcsc_reader_state* states,
                               pcsc_dword reader_count);

}
