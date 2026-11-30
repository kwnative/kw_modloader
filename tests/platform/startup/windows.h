/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader */
#ifndef KWMOD_STARTUP_TEST_WINDOWS_H
#define KWMOD_STARTUP_TEST_WINDOWS_H
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
typedef uint32_t DWORD;
typedef int BOOL;
typedef void *HANDLE;
typedef void *HMODULE;
typedef void *HINSTANCE;
typedef char *LPSTR;
#define WINAPI __attribute__((stdcall))
#define __cdecl __attribute__((cdecl))
#define MEM_COMMIT 0x1000u
#define MEM_RESERVE 0x2000u
#define MEM_RELEASE 0x8000u
#define PAGE_EXECUTE_READ 0x20u
#define PAGE_EXECUTE_READWRITE 0x40u
#define PAGE_READWRITE 4u
#define PF_XMMI_INSTRUCTIONS_AVAILABLE 6u
BOOL VirtualProtect(void *, size_t, DWORD, DWORD *);
void *VirtualAlloc(void *, size_t, DWORD, DWORD);
BOOL VirtualFree(void *, size_t, DWORD);
HANDLE GetCurrentProcess(void);
BOOL FlushInstructionCache(HANDLE, const void *, size_t);
HMODULE GetModuleHandleW(const wchar_t *);
void OutputDebugStringA(const char *);
BOOL IsProcessorFeaturePresent(DWORD);
DWORD GetLastError(void);
void SetLastError(DWORD);
#endif
