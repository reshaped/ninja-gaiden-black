; pow takes x and y as doubles on the stack. _CIpow uses the x87 stack with y on
; top. either argument being infinite selects _powhlp

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _fload_withFB:near
        extrn   _load_CW:near
        extrn   _twoToTOS:near
        extrn   _powhlp:near
        extrn   _startTwoArgErrorHandling:near
        extrn   check_range_exit:near
        extrn   restore_cw_and_return:near

        extrn   __fastflag:dword
        extrn   _indefinite:tbyte
        extrn   _infinity:tbyte

; HIGH_SIGN and HIGH_QUIET, in the bytes of a double that hold them
SIGN_BYTE       equ     HIGH_SIGN shr 24
QUIET_BYTE      equ     HIGH_QUIET shr 16

        .data
        public  half, pow_name
half            dq      0.5
pow_name        db      'pow', 0

        .code

; @asm abi: it jumps into pow_load, and holds no return
pow proc
        jmp     pow_load
        align   4
pow endp

; the arguments, two doubles, and a dword that nothing uses
ARGUMENT_ROOM   equ     8 + 8 + 4

; it stores x and y where pow_from_stack reads them, and keeps y on the x87
; stack
; @asm abi: it takes its arguments on the x87 stack
_CIpow proc
        jmp     on_stack
on_stack:
        sub     esp, ARGUMENT_ROOM
        fxch    st(1)
        fstp    qword ptr [esp]                 ; x
        fst     qword ptr [esp + 8]             ; y
        mov     eax, dword ptr [esp + 12]
        call    pow_from_stack
        add     esp, ARGUMENT_ROOM
        ret
_CIpow endp

; it loads y
; @asm abi: it holds no return, and runs on into pow_from_stack
pow_load proc
        lea     edx, [esp + 12]
        call    _fload_withFB
pow_load endp

; where x and y are once the control word is pushed, and the bytes that hold
; their quiet bits and signs
x_low           textequ <dword ptr [esp + 8]>
x_high          textequ <dword ptr [esp + 12]>
y_low           textequ <dword ptr [esp + 16]>
y_high          textequ <dword ptr [esp + 20]>
x_quiet         textequ <byte ptr [esp + 14]>
x_top           textequ <byte ptr [esp + 15]>
y_quiet         textequ <byte ptr [esp + 22]>
y_top           textequ <byte ptr [esp + 23]>

; y is on the x87 stack. copies of x and y lie above the return address as
; doubles. eax carries the high dword of y, except that pow passes only the
; exponent bits for a finite y. save the caller's control word on the stack for
; the return paths
; @asm opcode: fsave
pow_from_stack proc
        mov     ecx, eax
        push    eax
        fstcw   word ptr [esp]
        cmp     word ptr [esp], CW_DEFAULT
        jz      control_set
        call    _load_CW
control_set:
        and     ecx, HIGH_EXPONENT
        lea     edx, x_low
        cmp     ecx, HIGH_EXPONENT
        jz      y_special
        call    _fload_withFB                   ; x
        jz      x_special_y_finite
        test    eax, HIGH_EXPONENT
        jz      x_denormal_or_zero

; x finite and not 0, y finite: 2 to the y log2 |x|, negated for a negative x
; and an odd y. a negative x with a y that isn't an integer is a domain error
x_ordinary:
        mov     cl, x_top
        and     cl, SIGN_BYTE
        jnz     x_negative
power:
        fyl2x
        call    _twoToTOS
        cmp     cl, _D_ODD
        jnz     checked
        fchs
checked:
        cmp     __fastflag, 0
        jnz     restore_cw_and_return
        lea     ecx, pow_name
        mov     edx, OP_POW
        jmp     check_range_exit

; eax is the error
error:
        cmp     __fastflag, 0
        jnz     restore_cw_and_return
        lea     ecx, pow_name
        mov     edx, OP_POW
        call    _startTwoArgErrorHandling
        pop     edx
        ret

; y is a NaN: the result is the sum of x and y
y_nan:
        lea     edx, x_low
        call    _fload_withFB
        test    y_quiet, QUIET_BYTE
        jnz     nan_as_domain
        inc     ecx
        jmp     test_x
; @bug logic: a NaN's errors are the reverse of those _convertTOStoQNaN and
; _tosnan1 give. a quiet one comes here, to ERROR_DOMAIN, for which _87except
; reports an invalid operation. a signalling one, with no quiet one beside it,
; gets ERROR_QUIET_NAN, for which it reports nothing
nan_as_domain:
        faddp   st(1), st
        mov     eax, ERROR_DOMAIN
        jmp     error
x_nan:
        test    x_quiet, QUIET_BYTE
        jnz     nan_as_domain
nan_as_quiet:
        faddp   st(1), st
        mov     eax, ERROR_QUIET_NAN
        jmp     error

x_special_y_finite:
        xor     ecx, ecx
        jmp     test_x

; y is an infinity or a NaN
y_special:
        xor     ecx, ecx
        and     eax, HIGH_MANTISSA
        or      eax, y_low
        jnz     y_nan
        lea     edx, x_low
        call    _fload_withFB

; a NaN x gives a NaN. for any other x, ecx is 1 where y is a signalling NaN,
; else 0
test_x:
        mov     eax, x_high
        mov     edx, eax
        and     eax, HIGH_EXPONENT
        and     edx, HIGH_MANTISSA
        cmp     eax, HIGH_EXPONENT
        jnz     x_not_nan
        or      edx, x_low
        jnz     x_nan
x_not_nan:
        test    ecx, ecx
        jnz     nan_as_quiet

; an infinite x or y: _powhlp stores its result at ecx, below the x87's state,
; which is saved around the call. it returns nonzero for a domain error
        sub     esp, RESULT_SIZE + FSAVE_SIZE
        mov     ecx, esp
        push    ecx
        sub     esp, 16
        fstp    qword ptr [esp]
        fstp    qword ptr [esp + 8]
        fsave   [ecx + RESULT_SIZE]
        call    _powhlp
        add     esp, 16
        pop     ecx
        frstor  [ecx + RESULT_SIZE]
        fld     qword ptr [ecx]
        add     esp, RESULT_SIZE + FSAVE_SIZE
        test    eax, eax
        jz      restore_cw_and_return
        mov     eax, ERROR_DOMAIN
        jmp     error

; a denormal base follows the ordinary path. zero raised to zero gives 1. a zero
; base with a positive exponent gives zero, and a negative exponent gives
; infinity and a singularity. for -0 raised to an odd power, the zero or
; infinity result is negative
x_denormal_or_zero:
        mov     eax, x_high
        and     eax, HIGH_MANTISSA
        or      eax, x_low
        jnz     x_ordinary
        fstp    st(0)
        mov     eax, y_high
        and     eax, not HIGH_SIGN
        or      eax, y_low
        jz      zero_to_zero
        call    pow_integer_kind
        mov     ch, x_top
        shr     ch, 7
        test    dword ptr y_top, SIGN_BYTE      ; the mask tests y_top alone
        jz      zero_to_positive
        fld     _infinity
        test    cl, ch
        jz      zero_sign
        fchs
zero_sign:
        mov     eax, ERROR_SING
        jmp     error
zero_to_positive:
        fldz
        test    cl, ch
        jz      restore_cw_and_return
        fchs
        jmp     restore_cw_and_return
zero_to_zero:
        fstp    st(0)
        fld1
        jmp     restore_cw_and_return

x_negative:
        fld     st(1)
        call    pow_integer_kind
        fchs
        test    cl, cl                          ; _D_NOINT
        jnz     power
        fstp    st(0)
        fstp    st(0)
        fld     _indefinite
        mov     eax, ERROR_DOMAIN
        jmp     error
pow_from_stack endp

; it pops a number off the x87 stack, and returns in cl the _D_ kind it was
; @asm opcode: frndint and sahf
pow_integer_kind proc
        fld     st(0)
        frndint
        fcomp   st(1)
        mov     cl, _D_NOINT
        fstsw   ax
        sahf
        jnz     not_integer
        fmul    half
        inc     cl
        fld     st(0)
        frndint
        fcompp
        fstsw   ax
        sahf
        jnz     odd
        inc     cl
odd:
        ret
not_integer:
        fstp    st(0)
        ret
pow_integer_kind endp

        end
