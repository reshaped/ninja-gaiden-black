; _trandisp1 and _trandisp2 dispatch to x87 implementations of exp, pow and
; logarithms. only the unused exp table is linked. the hyperbolic functions in
; fsinh.asm reach trans_return_infinity_overflow and _ffexpm1, which can branch
; to power_out_of_range. the rest goes unused
;
; the final argument is on top of the x87 stack. cl flags its sign and ch flags
; the other argument's sign. each routine leaves one result and records errors
; in the trans_error field of the trans.inc frame

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _powhlp:near
        extrn   _infinity:tbyte

; in trandisp.asm
        extrn   trans_return_top_of_two:near
        extrn   trans_return_zero:near
        extrn   trans_return_one_of_two:near
        extrn   trans_return_one:near
        extrn   trans_return_indefinite_of_two:near
        extrn   trans_return_indefinite:near
        extrn   trans_set_domain_error:near
        extrn   _tosnan1:near

; fpieee.h's _FpCodeExp
OP_EXP          equ     20

        .data
        public  minus_infinity, exp_argument_limit, exp_integer_limit
        public  one_less_root_half, exp_half, exp_table

minus_infinity  dt      0ffff8000000000000000h

; 32767.5 times the natural logarithm of 2. nothing reads it
exp_argument_limit dt   0400db1716685b9d7a7dch

; 32767.5. 2 to a power of this or more, of either sign, is out of range
exp_integer_limit dt    0400dffff000000000000h

; 1 less the square root of a half. nothing reads it
one_less_root_half dt   03ffd95f619980c4336f7h

exp_half        dq      0.5

; laid out as trans.inc says
exp_table       db      3, 'exp', (TABLE_ARGUMENTS - TABLE_NAME - 3) dup (0)
                db      1
                dw      OP_EXP
                dd      exp_ordinary
                dd      trans_return_one
                dd      _tosnan1
                dd      exp_of_infinity

        .code

; x to the power y, with y on top of the x87 stack and each a normal number: 2
; to the y log2 |x|, negated for a negative x and an odd y. a negative x with a
; y that isn't an integer gives the indefinite. exp_ordinary is 2 to the x
; log2 e
; @asm opcode: fldl2e and fscale
pow_ordinary proc
        mov     trans_error, CHECK_RANGE
        or      ch, ch
        jnz     negative_base
        fxch    st(1)
power:
        fyl2x
        jmp     two_to_the_top
exp_ordinary::
        mov     trans_error, CHECK_RANGE
        xor     ch, ch
        fldl2e
        fmulp   st(1), st

; compute 2^x for x on top of the stack. _ffexpm1 splits x into integer and
; fractional parts. take the reciprocal of 2^abs(fraction) for a negative
; fraction, then scale by 2^integer. a nonzero ch negates the result
two_to_the_top:
        call    _ffexpm1
        fld1
        faddp   st(1), st
        test    trans_status_high, STATUS_C0
        jz      fraction_positive
        fld1
        fdivrp  st(1), st
fraction_positive:
        test    dl, STATUS_C3
        jnz     scaled
        fscale
scaled:
        or      ch, ch
        jz      positive
        fchs
positive:
        jmp     trans_return_top_of_two

negative_base:
        call    _isintTOS
        or      eax, eax
        jz      to_indefinite
        xor     ch, ch
        cmp     eax, _D_EVEN
        jz      even_power
        not     ch
even_power:
        fxch    st(1)
        fabs
        jmp     power

; the remaining pow and logarithm handlers run up to power_out_of_range. this
; handler replaces two arguments with 1
        jmp     trans_return_one_of_two
to_indefinite:
        jmp     trans_return_indefinite_of_two

; an infinity in place of two arguments, for a division by zero
        fstp    st(0)
        fstp    st(0)
        fld     _infinity
        mov     trans_error, ERROR_SING
        ret

; the natural logarithm of the argument, or the indefinite where it is 0 or
; negative
        fldln2
        fxch    st(1)
        ftst
        fstsw   trans_status
        fwait
        test    trans_status_high, STATUS_C3 or STATUS_C0
        jnz     to_indefinite
        fyl2x
        ret

; -infinity in place of the argument, for a division by zero
        mov     trans_error, ERROR_SING
        fstp    st(0)
        fld     minus_infinity
        ret

; the logarithm of an infinity: +infinity itself, and the indefinite for
; -infinity
        or      cl, cl
        jnz     to_indefinite_one
        ret

; two routines: the logarithm to the base 10 of the argument, and its natural
; logarithm. each gives the indefinite for a negative argument
        fldlg2
        jmp     logarithm
        fldln2
logarithm:
        fxch    st(1)
        or      cl, cl
        jnz     to_indefinite
        fyl2x
        ret

; replace two arguments with 1
        jmp     trans_return_one_of_two

; for a zero base, return zero for a positive exponent or report a singularity
; and load infinity for a negative exponent. a base of -0 and an odd exponent
; make either result negative
        call    _isintTOS
        fstp    st(0)
        fstp    st(0)
        or      cl, cl
        jnz     zero_to_negative
        fldz
        cmp     eax, _D_ODD
        jnz     zero_done
        or      ch, ch
        jz      zero_done
        fchs
zero_done:
        ret
zero_to_negative:
        mov     trans_error, ERROR_SING
        fld     _infinity
        cmp     eax, _D_ODD
        jnz     zero_done
        or      ch, ch
        jz      zero_done
        fchs
        jmp     zero_done

; 0 in place of two arguments, or from to_zero_one in place of one
        fstp    st(0)
to_zero_one::
        jmp     trans_return_zero
; the indefinite in place of two arguments, or from to_indefinite_one in place
; of one
        fstp    st(0)
to_indefinite_one:
        jmp     trans_return_indefinite

; _ffexpm1 jumps here for a power out of range. it drops the return address, and
; so returns from _ffexpm1's caller. a positive power gives an infinity, negated
; where ch is nonzero, and a negative one 0 with an underflow
power_out_of_range::
        pop     eax
        ftst
        fstsw   trans_status
        fwait
        test    trans_status_high, STATUS_C0
        jnz     to_underflow
        fstp    st(0)
        fld     _infinity
        or      ch, ch
        jz      overflow_positive
        fchs
overflow_positive:
        ret
to_underflow:
        mov     trans_error, ERROR_UNDERFLOW
        jmp     trans_return_zero
pow_ordinary endp

; +infinity in place of two arguments, with an overflow
; @asm abi: it holds no return, and runs on into trans_return_infinity_overflow
trans_return_infinity_of_two_overflow proc
        fstp    st(0)
trans_return_infinity_of_two_overflow endp

; +infinity in place of one argument, with an overflow
; @asm operand: an 80-bit fld, a width the compiler gives no C type
trans_return_infinity_overflow proc
        fstp    st(0)
        fld     _infinity
        mov     trans_error, ERROR_OVERFLOW
        ret
trans_return_infinity_overflow endp

; e to an infinity: 0 for -infinity, and +infinity itself
; @asm operand: an 80-bit fld, a width the compiler gives no C type
exp_of_infinity proc
        or      cl, cl
        jnz     to_zero_one
        fstp    st(0)
        fld     _infinity
        ret
exp_of_infinity endp

; replaces the power p on top of the x87 stack by n, the nearest integer, with
; 2^|p - n| - 1 above it. STATUS_C0 is then set in trans_status where p is below
; n, and STATUS_C3 in dl where n is 0. it goes to power_out_of_range where |p|
; is exp_integer_limit or more
; @asm opcode: frndint and f2xm1
_ffexpm1 proc
        fld     st(0)
        fabs
        fld     exp_integer_limit
        fcompp
        fstsw   trans_status
        fwait
        test    trans_status_high, STATUS_C3 or STATUS_C0
        jnz     power_out_of_range
        fld     st(0)
        frndint
        ftst
        fstsw   trans_status
        fwait
        mov     dl, trans_status_high
        fxch    st(1)
        fsub    st, st(1)
        ftst
        fstsw   trans_status
        fabs
        f2xm1
        ret
_ffexpm1 endp

; returns in eax the _D_ kind of the number on top of the x87 stack, and leaves
; the stack as it was
; @asm opcode: frndint and sahf
_isintTOS proc
        fld     st(0)
        frndint
        fcomp   st(1)
        fstsw   ax
        sahf
        jnz     not_integer
        fld     st(0)
        fmul    exp_half
        fld     st(0)
        frndint
        fcompp
        fstsw   ax
        sahf
        jz      is_even
        mov     eax, _D_ODD
done:
        ret
not_integer:
        mov     eax, _D_NOINT
        jmp     done
is_even:
        mov     eax, _D_EVEN
        jmp     done
_isintTOS endp

; x to the power y through _powhlp, for an infinite x or y, with y on top. fsave
; empties the x87's stack and masks every exception for the call
; @asm opcode: fsave
_usepowhlp proc
        push    esi
        sub     esp, RESULT_SIZE + FSAVE_SIZE
        mov     esi, esp
        push    esi
        sub     esp, 8
        fstp    qword ptr [esp]                 ; y
        sub     esp, 8
        fstp    qword ptr [esp]                 ; x
        fsave   [esi + RESULT_SIZE]
        call    _powhlp
        add     esp, 8 + 8 + 4                  ; x, y and the result's address
        frstor  [esi + RESULT_SIZE]
        fld     qword ptr [esi]
        add     esp, RESULT_SIZE + FSAVE_SIZE
        pop     esi
        test    eax, eax
        jz      done
        jmp     trans_set_domain_error
done:
        ret
_usepowhlp endp

        end
