; acos, asin and pow bypass the dispatcher. each saves the caller's control word
; in the low half of a dword on the stack. all exits restore the control word,
; pop the dword into edx and return to the original caller

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _startOneArgErrorHandling:near
        extrn   _startTwoArgErrorHandling:near

; the masks of the six exceptions and reserved bit 6, as CW_DEFAULT holds them
CW_MASKS        equ     IMCW_EM or 40h

; the bytes of an 80-bit number
EXTENDED_SIZE   equ     10

        .const

; between one and largest stand CW_DEFAULT and the 80-bit number pi times 2 to
; the 62nd, which no instruction names
one             dq      1.0
                dw      CW_DEFAULT
                dt      403ec90fdaa22168c235r
largest         dq      1.7976931348623157e+308
least_normal    dq      2.2250738585072014e-308
scale_down      dq      -1536.0
scale_up        dq      1536.0
infinity        dq      7ff0000000000000r
zero            dq      0.0

        .code

; it replaces x on top of the x87 stack by 2 to the x. f2xm1 takes only a
; fraction, x less the integer nearest it, and fscale puts the integer back
; @asm opcode: f2xm1 and fscale
_twoToTOS proc
        fld     st(0)
        frndint
        fsubr   st(1), st
        fxch    st(1)
        fchs
        f2xm1
        fld1
        faddp   st(1), st
        fscale
        fstp    st(1)
        ret
_twoToTOS endp

; it loads the word the function runs under: its caller's precision, rounding to
; nearest, every exception masked. the word goes through the high half of the
; function's dword
; @asm opcode: fldcw
_load_CW proc
        mov     edx, dword ptr [esp + 4]
        and     edx, IMCW_PC
        or      edx, CW_MASKS
        mov     word ptr [esp + 6], dx
        fldcw   word ptr [esp + 6]
        ret
_load_CW endp

; it makes the NaN on top of the x87 stack quiet, given its high dword in
; eax. it returns ERROR_QUIET_NAN in eax for a quiet one, and ERROR_DOMAIN for a
; signalling one. the addition that quiets it needs the invalid operation
; masked. unmasked, the NaN stays, and the x87 raises the exception at its next
; waiting instruction
; @asm abi: it takes and returns the NaN on the x87 stack, and returns the error
; in eax too
_convertTOStoQNaN proc
        test    eax, HIGH_QUIET
        jz      signalling
        mov     eax, ERROR_QUIET_NAN
        ret
signalling:
        fadd    one
        mov     eax, ERROR_DOMAIN
        ret
_convertTOStoQNaN endp

; it loads the double edx points to. for a finite one, it returns the zero flag
; clear and the exponent's bits in eax. for an infinity or a NaN, it returns the
; zero flag set and the high dword in eax, and changes ecx, to 0 for an
; infinity
;
; it builds those two as 80-bit numbers on the stack, so that a signalling NaN
; raises nothing. the shift carries the exponent's lowest bit into the 80-bit
; number's explicit 1
; @asm operand: fld of 80 bits, a width no C type has
_fload_withFB proc
        mov     eax, dword ptr [edx + 4]
        and     eax, HIGH_EXPONENT
        cmp     eax, HIGH_EXPONENT
        je      special
        fld     qword ptr [edx]
        ret
special:
        mov     eax, dword ptr [edx + 4]
        sub     esp, EXTENDED_SIZE
        or      eax, EXTENDED_EXPONENT
        mov     dword ptr [esp + 6], eax
        mov     eax, dword ptr [edx + 4]
        mov     ecx, dword ptr [edx]
        shld    eax, ecx, EXTENDED_SHIFT
        shl     ecx, EXTENDED_SHIFT
        mov     dword ptr [esp + 4], eax
        mov     dword ptr [esp], ecx
        fld     tbyte ptr [esp]
        add     esp, EXTENDED_SIZE
        test    eax, 0
        mov     eax, dword ptr [edx + 4]
        ret
_fload_withFB endp

; test the double on the x87 stack using the copy above the return address. eax
; and the zero flag have the same meaning as in _fload_withFB
; @asm abi: it returns in the zero flag too
_checkTOS_withFB proc
        mov     eax, dword ptr [esp + 8]
        and     eax, HIGH_EXPONENT
        cmp     eax, HIGH_EXPONENT
        je      special
        ret
special:
        mov     eax, dword ptr [esp + 8]
        ret
_checkTOS_withFB endp

; the way out that reports nothing
; @asm opcode: fldcw
restore_cw_and_return proc
        cmp     word ptr [esp], CW_DEFAULT
        je      restored
        fldcw   word ptr [esp]
restored:
        pop     edx
        ret
restore_cw_and_return endp

; the way out of a function of one argument whose result is always in a double's
; range. it takes the function's name in ecx and its operation in edx
; @asm opcode: fldcw
_math_exit proc
        mov     ax, word ptr [esp]
        cmp     ax, CW_DEFAULT
        je      restored
        and     ax, IEM_INEXACT
; @bug logic: the test is the reverse of check_range_exit's, so an inexact
; result is reported only where the caller's word masks it. the error handling
; then raises nothing and sets no errno. where the word leaves it unmasked, the
; restore loads that word over the flag already set. the x87 then raises the
; exception at the caller's next waiting instruction
        jz      restore
        fstsw   ax
        and     ax, ISW_INEXACT
        jz      restore
        mov     eax, ERROR_INEXACT
        call    _startOneArgErrorHandling
        pop     edx
        ret
restore:
        fldcw   word ptr [esp]
restored:
        pop     edx
        ret
_math_exit endp

; check_range_exit without its test for an underflow. nothing calls it
; @asm abi: it jumps into the middle of check_range_exit
check_overflow_exit proc
        sub     esp, 8
        fst     qword ptr [esp]
        mov     eax, dword ptr [esp + 4]
        add     esp, 8
        and     eax, HIGH_EXPONENT
        jmp     test_overflow
check_overflow_exit endp

; the way out that tests the result's range. it takes the function's name in ecx
; and its operation in edx. a result with no exponent has underflowed, and one
; whose exponent is all ones has overflowed. the error handling takes the first
; scaled up by 2 to the 1536th, and the second scaled down by it. where that is
; still out of range, it takes a zero or an infinity
;
; a result in range is reported inexact where the caller's word leaves that
; unmasked
; @asm opcode: fscale
check_range_exit proc
        sub     esp, 8
        fst     qword ptr [esp]
        mov     eax, dword ptr [esp + 4]
        add     esp, 8
        and     eax, HIGH_EXPONENT
        jz      underflow
test_overflow::
        cmp     eax, HIGH_EXPONENT
        je      overflow
        mov     ax, word ptr [esp]
        cmp     ax, CW_DEFAULT
        je      restored
        and     ax, IEM_INEXACT
        jnz     restore
        fstsw   ax
        and     ax, ISW_INEXACT
        jz      restore
        mov     eax, ERROR_INEXACT
report:
        cmp     edx, OP_POW
        je      two_arguments
        call    _startOneArgErrorHandling
        pop     edx
        ret
two_arguments:
        call    _startTwoArgErrorHandling
        pop     edx
        ret
restore:
        fldcw   word ptr [esp]
restored:
        pop     edx
        ret

underflow:
        fld     scale_up
        fxch    st(1)
        fscale
        fstp    st(1)
        fld     st(0)
        fabs
        fcomp   least_normal
        fstsw   ax
        sahf
        mov     eax, ERROR_UNDERFLOW
        jae     report
        fmul    zero
        jmp     report

overflow:
        fld     scale_down
        fxch    st(1)
        fscale
        fstp    st(1)
        fld     st(0)
        fabs
        fcomp   largest
        fstsw   ax
        sahf
        mov     eax, ERROR_OVERFLOW
        jbe     report
        fmul    infinity
        jmp     report
check_range_exit endp

        end
