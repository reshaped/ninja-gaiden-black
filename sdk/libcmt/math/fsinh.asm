; the dispatcher passes the argument on the x87 stack, its sign in cl and the
; trans.inc frame in ebp. sinh, cosh and tanh replace the argument with the
; result
;
; when x * log2(e) rounds to zero, sinh_exp computes exp(x) - 1 directly to
; avoid cancellation near zero

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   trans_return_top_of_two:near
        extrn   trans_return_top:near
        extrn   trans_return_one:near
        extrn   _tosnan1:near
        extrn   trans_negate_if_negative:near
        extrn   trans_return_infinity_overflow:near
        extrn   _ffexpm1:near

        extrn   _infinity:tbyte

; fpieee.h's _FpCodeCosh, _FpCodeSinh and _FpCodeTanh
OP_COSH         equ     19
OP_SINH         equ     31
OP_TANH         equ     33

        .data
        public  sinh_table, cosh_table, tanh_table

; about 19.06, past which tanh rounds to 1 as a double
tanh_limit      dt      4003987e0c9996699000r

; the tables, laid out as trans.inc says. sinh and tanh give a zero or a
; denormal back as it is, and cosh gives 1
sinh_table      db      4, 'sinh', (TABLE_ARGUMENTS - TABLE_NAME - 4) dup (0)
                db      1
                dw      OP_SINH
                dd      _fFSINH
                dd      trans_return_top
                dd      _tosnan1
                dd      sinh_of_infinity

cosh_table      db      4, 'cosh', (TABLE_ARGUMENTS - TABLE_NAME - 4) dup (0)
                db      1
                dw      OP_COSH
                dd      cosh_of_number
                dd      trans_return_one
                dd      _tosnan1
                dd      cosh_of_infinity

tanh_table      db      4, 'tanh', (TABLE_ARGUMENTS - TABLE_NAME - 4) dup (0)
                db      1
                dw      OP_TANH
                dd      tanh_of_number
                dd      trans_return_top
                dd      _tosnan1
                dd      tanh_of_infinity

        .code

; sinh x = (e^x - e^-x) / 2. the tables' other routines in this file are labels
; inside this procedure
; @asm opcode: fscale
_fFSINH proc
        mov     trans_error, CHECK_OVERFLOW
        call    sinh_exp
        or      bl, bl
        jz      sinh_overflow
        call    sinh_push_negated
        fsubp   st(1), st
        jmp     halve

; tanh x = (e^x - e^-x) / (e^x + e^-x). from tanh_limit on it is 1 with the sign
; of x, and inexact
tanh_of_number::
        fld     st(0)
        fabs
        fld     tanh_limit
        fcompp
        fstsw   trans_status
        fwait
        test    trans_status_high, STATUS_C3 or STATUS_C0
        jnz     tanh_one
        call    sinh_exp
        or      bl, bl
        jz      tanh_one
        fld     st(0)
        call    sinh_add_negated
        fxch    st(1)
        call    sinh_push_negated
        fsubp   st(1), st
        fdivrp  st(1), st
        ret

; cosh x = (e^x + e^-x) / 2
cosh_of_number::
        mov     trans_error, CHECK_OVERFLOW
        call    sinh_exp
        or      bl, bl
        jz      cosh_overflow
        call    sinh_add_negated
halve:
        fld1
        fchs
        fxch    st(1)
        fscale
        jmp     trans_return_top_of_two

sinh_of_infinity::
        fstp    st(0)
        fld     _infinity
        jmp     trans_negate_if_negative

cosh_of_infinity::
        fstp    st(0)
        fld     _infinity
        ret

; nothing reaches this
        ret

sinh_overflow:
        call    trans_return_infinity_overflow
signed:
        jmp     trans_negate_if_negative
cosh_overflow:
        jmp     trans_return_infinity_overflow
tanh_one:
        mov     trans_error, ERROR_INEXACT
tanh_of_infinity::
        call    trans_return_one
        jmp     signed
_fFSINH endp

; replace x with e^x when bh is set, or e^x - 1 when clear. success sets bl. for
; an excessive |x|, _ffexpm1 returns directly to the caller of sinh_exp with bl
; clear
; @asm opcode: fldl2e and fscale
sinh_exp proc
        fldl2e
        fmulp   st(1), st
        xor     ebx, ebx
        call    _ffexpm1
        not     bl

; _ffexpm1 returns 2^abs(fraction) - 1. for a negative fraction compute the
; reciprocal of 2^abs(fraction) before subtracting 1
        test    trans_status_high, STATUS_C0
        jz      positive
        call    sinh_push_negated
        fxch    st(1)
        fstp    st(0)
; a set C3 bit in dl means the integer part was zero. keep e^x - 1 in that case
positive:
        test    dl, STATUS_C3
        jnz     done
        not     bh
        fld1
        faddp   st(1), st
        fscale
done:
        jmp     trans_return_top_of_two
sinh_exp endp

; replace the result of sinh_exp with e^x + e^-x
; @asm abi: bh identifies which form sinh_exp returned
sinh_add_negated proc
        call    sinh_push_negated
        faddp   st(1), st
        or      bh, bh
        jnz     done
        fld1
        fadd    st(1), st
        faddp   st(1), st
done:
        ret
sinh_add_negated endp

; it pushes the same form of -x above sinh_exp's result: 1 / y above a y with bh
; nonzero, or 1 / y - 1 above a y - 1 with bh 0
; @asm abi: it takes in bh which form sinh_exp left
sinh_push_negated proc
        fld     st(0)
        fld1
        or      bh, bh
        jnz     divide
        fadd    st, st(1)
        fchs
        fxch    st(1)
divide:
        fdivrp  st(1), st
        ret
sinh_push_negated endp

        end
