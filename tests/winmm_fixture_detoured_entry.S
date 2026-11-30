/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 * Synthetic prior entry detour and CRT shape; no retail game code. */
.text
.globl _kw_fixture_entry
_kw_fixture_entry:
    .byte 0xe9
    .long _kw_fixture_prior_detour-.-4
    .byte 0xe9
    .long _kw_fixture_crt-.-4
_kw_fixture_prior_detour:
    call _kw_fixture_cookie_init
    jmp _kw_fixture_entry+5
_kw_fixture_cookie_init:
    pushl %ebp
    .byte 0x8b,0xec
    subl $16,%esp
    movl _kw_fixture_cookie_value,%eax
    andl $0,-8(%ebp)
    andl $0,-4(%ebp)
    pushl %ebx
    pushl %edi
    movl $0xbb40e64e,%edi
    movl $0x12345678,_kw_fixture_cookie_value
    movl $0xedcba987,_kw_fixture_cookie_value+4
    call _kw_fixture_cookie
    popl %edi
    popl %ebx
    leave
    ret
_kw_fixture_crt:
    pushl $0x58
    pushl $_kw_fixture_exception_data
    call _kw_fixture_seh
    pushl %ebp
    movl %esp,%ebp
    subl $128,%esp
    call _kw_fixture_globals
    movl $0,-60(%ebp)
    leal _kw_fixture_arguments,%esi
    testb $1,-60(%ebp)
    je 1f
    movzwl -56(%ebp),%eax
    jmp 2f
1:  pushl $10
    popl %eax
2:  pushl %eax
    pushl %esi
    pushl $0
    pushl $___ImageBase
    call _kw_fixture_main@16
    movl %eax,_kw_fixture_result
    cmpl $0,_kw_fixture_managed
    pushl %eax
    call _ExitProcess@4
_kw_fixture_seh:
    ret $8
.data
_kw_fixture_cookie_value: .long 0xbb40e64e
                         .long 0x44bf19b1
_kw_fixture_exception_data: .long 0
_kw_fixture_arguments: .asciz "fixture"
.globl _kw_fixture_result
_kw_fixture_result: .long 0
_kw_fixture_managed: .long 0
