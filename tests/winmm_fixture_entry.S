/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
.text
.globl _kw_fixture_entry
_kw_fixture_entry:
    call _kw_fixture_cookie
    .byte 0xe9
    .long _kw_fixture_crt-.-4
_kw_fixture_crt:
    pushl %ebp
    movl %esp,%ebp
    subl $128,%esp
    call _kw_fixture_globals
    movl $0,-60(%ebp)
    leal _kw_fixture_arguments,%esi
    /* Retail VC80 post-initializer WinMain call shape. */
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
.data
_kw_fixture_arguments: .asciz "fixture"
.globl _kw_fixture_result
_kw_fixture_result: .long 0
_kw_fixture_managed: .long 0
