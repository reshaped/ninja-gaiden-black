; asin takes a double on the stack. the compiler intrinsic _CIasin uses the x87
; stack

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _checkTOS_withFB:near
        extrn   _fload_withFB:near
        extrn   _load_CW:near
        extrn   _math_exit:near
        extrn   _convertTOStoQNaN:near
        extrn   _startOneArgErrorHandling:near
        extrn   restore_cw_and_return:near

; nonzero to skip the error handling. nothing sets it
        extrn   __fastflag:dword

        extrn   _indefinite:tbyte
        extrn   half_pi:tbyte

; fpieee.h's _FpCodeAsin
OP_ASIN         equ     14

        .data
        public  asin_name
asin_name       db      'asin', 0

        .code

; the argument, a double, and a dword that nothing reads
ARGUMENT_ROOM   equ     8 + 4

; @asm abi: it takes its argument on the x87 stack
_CIasin proc
        sub     esp, ARGUMENT_ROOM
        fst     qword ptr [esp]
        call    _checkTOS_withFB
        call    asin_from_stack
        add     esp, ARGUMENT_ROOM
        ret
_CIasin endp

; @asm abi: it holds no return, and runs on into asin_from_stack
asin proc
        lea     edx, [esp + 4]
        call    _fload_withFB
asin endp

; where the argument is once the control word is pushed
x_low           textequ <dword ptr [esp + 8]>
x_high          textequ <dword ptr [esp + 12]>

; it takes the argument on the x87 stack and as a double above the return
; address, with eax and the zero flag as _fload_withFB leaves them. the dword it
; pushes holds the caller's control word, for the ways out. an infinity or a NaN
; runs under that word too
; @asm opcode: fstcw
asin_from_stack proc
        push    edx
        fstcw   word ptr [esp]
        jz      special
        cmp     word ptr [esp], CW_DEFAULT
        jz      control_set
        call    _load_CW
control_set:
        cmp     eax, HIGH_EXPONENT_ONE
        jae     one_or_more

; |x| < 1: atan2(x, sqrt((1 + x) * (1 - x)))
        fld1
        fadd    st, st(1)
        fld1
        fsub    st, st(2)
        fmulp   st(1), st
        fsqrt
        fpatan
done:
        cmp     __fastflag, 0
        jnz     restore_cw_and_return
        mov     edx, OP_ASIN
        lea     ecx, asin_name
        jmp     _math_exit

; |x| = 1 gives pi over 2 with the sign of x. a larger |x| is a domain error
one_or_more:
        ja      domain
        mov     eax, x_high
        mov     ecx, eax
        and     eax, HIGH_MANTISSA
        or      eax, x_low
        jnz     domain
        and     ecx, HIGH_SIGN
        fstp    st(0)
        fld     half_pi
        jz      done
        fchs
        jmp     done

; a NaN gives itself, made quiet where the caller's word masks the invalid
; exception. an infinity is a domain error
nan:
        call    _convertTOStoQNaN
        jmp     error
special:
        test    eax, HIGH_MANTISSA
        jnz     nan
        cmp     x_low, 0
        jnz     nan
domain:
        fstp    st(0)
        fld     _indefinite
        mov     eax, ERROR_DOMAIN
error:
        cmp     __fastflag, 0
        jnz     restore_cw_and_return
        mov     edx, OP_ASIN
        lea     ecx, asin_name
        call    _startOneArgErrorHandling
        pop     edx
        ret
asin_from_stack endp

        end
