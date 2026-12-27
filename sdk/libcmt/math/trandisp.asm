; _trandisp1 and _trandisp2 receive the function table in edx, arguments on the
; x87 stack and the trans.inc frame in ebp. they load the control word and
; dispatch by operand class
;
; cl holds the sign of the top operand and ch the sign of the next, each
; CLASS_NEGATIVE or zero. the selected routine leaves only its result on the x87
; stack

        .386
        .387
        .model  flat, C

        include trans.inc

; the control word that every function but the square root runs under. it rounds
; to nearest
CW_RUN          equ     IIC_AFFINE or IPC_64 or IMCW_EM

; a class index: fxam's condition codes C2, C1, C0 and C3, from bit 3 down. C1
; is the sign
CLASS_BITS      equ     0fh
CLASS_NEGATIVE  equ     04h

; it loads CW_RUN, or for the square root the caller's rounding at 53 bits with
; every exception masked
load_run_word macro
        local   run_word, set_word
        cmp     byte ptr [edx + TABLE_OPERATION], OP_SQRT
        jne     run_word
        mov     bx, trans_saved_cw
        or      bh, high IPC_53
        and     bh, high (IPC_53 or not IMCW_PC)
        mov     bl, IMCW_EM
        jmp     set_word
run_word:
        mov     bx, CW_RUN
set_word:
        mov     trans_cw, bx
        fldcw   trans_cw
endm

; it turns the high byte of fxam's status word, in reg, into a class index in
; reg's low bits. it returns in al the offset of the class's routine, from
; class_routines at ebx
class_routine macro reg
        shl     reg, 1
        sar     reg, 1
        rol     reg, 1
        mov     al, reg
        and     al, CLASS_BITS
        xlat
endm

        .data

; the x87's indefinite, a negative quiet NaN, and pi over 2
        public  _indefinite, half_pi
_indefinite     dt      0ffffc000000000000000r
half_pi         dt      3fffc90fdaa22168c235r

one             dq      1.0

; each class's routine in a table, by class index. C1 is the sign, so each row
; of four comes twice
class_routines  db      ROUTINE_NAN, ROUTINE_ZERO, ROUTINE_NAN, ROUTINE_NAN
                db      ROUTINE_NAN, ROUTINE_ZERO, ROUTINE_NAN, ROUTINE_NAN
                db      ROUTINE_NORMAL, ROUTINE_ZERO, ROUTINE_INFINITY, ROUTINE_NAN
                db      ROUTINE_NORMAL, ROUTINE_ZERO, ROUTINE_INFINITY, ROUTINE_NAN

        .code

; @asm opcode: fxam and xlat
_trandisp1 proc
        load_run_word

        mov     ebx, offset class_routines
        fxam
        mov     trans_table, edx
        fstsw   trans_status
        mov     trans_error, 0
        fwait
        mov     cl, trans_status_high
        class_routine cl
        movsx   eax, al
        and     ecx, CLASS_NEGATIVE shl 8 or CLASS_NEGATIVE
        mov     ebx, edx
        add     ebx, eax
        add     ebx, TABLE_ROUTINES
        jmp     dword ptr [ebx]
_trandisp1 endp

; two argument classes select one of sixteen routines. the class of st(1)
; selects a group of four and the class of st(0) selects a routine within it
; @asm opcode: fxam and xlat
_trandisp2 proc
        load_run_word

        mov     ebx, offset class_routines
        fxam
        mov     trans_table, edx
        fstsw   trans_status
        mov     trans_error, 0
        fxch    st(1)
        mov     cl, trans_status_high
        fxam
        fstsw   trans_status
        fxch    st(1)
        mov     ch, trans_status_high
        class_routine ch
        mov     ah, al
        class_routine cl
        shl     ah, 1
        shl     ah, 1
        or      al, ah
        movsx   eax, al
        and     ecx, CLASS_NEGATIVE shl 8 or CLASS_NEGATIVE
        mov     ebx, edx
        add     ebx, eax
        add     ebx, TABLE_ROUTINES
        jmp     dword ptr [ebx]
_trandisp2 endp

; the routines that return one of two arguments

; a domain error, and the top argument
; @asm abi: it holds no return, and runs on into trans_return_top_of_two
trans_return_top_of_two_domain proc
        call    trans_set_domain_error
trans_return_top_of_two_domain endp

; the top argument, with the one under it dropped
; @asm abi: it holds no return, and runs on into trans_return_under_top
trans_return_top_of_two proc
        fxch    st(1)
trans_return_top_of_two endp

        public  trans_return_top

; the argument under the top one. trans_return_top is its ret, which leaves the
; x87 stack as it is
; @asm abi: it takes its arguments on the x87 stack
trans_return_under_top proc
        fstp    st(0)
trans_return_top::
        ret
trans_return_under_top endp

; a domain error, and the argument under the top one
; @asm abi: it takes its arguments on the x87 stack
trans_return_under_top_domain proc
        call    trans_set_domain_error
        jmp     trans_return_under_top
trans_return_under_top_domain endp

; 0 in place of two arguments, and of one
; @asm abi: it holds no return, and runs on into trans_return_zero
trans_return_zero_of_two proc
        fstp    st(0)
trans_return_zero_of_two endp

; @asm abi: it takes its argument on the x87 stack
trans_return_zero proc
        fstp    st(0)
        fldz
        ret
trans_return_zero endp

; 1 in place of two arguments, and of one
; @asm abi: it holds no return, and runs on into trans_return_one
trans_return_one_of_two proc
        fstp    st(0)
trans_return_one_of_two endp

; @asm abi: it takes its argument on the x87 stack
trans_return_one proc
        fstp    st(0)
        fld1
        ret
trans_return_one endp

; a NaN, and ERROR_QUIET_NAN where it is quiet, or ERROR_DOMAIN where it
; signals. the addition makes a signalling one quiet
; @asm abi: it writes its caller's frame through ebp
_tosnan1 proc
        fstp    trans_nan
        fld     trans_nan
        test    trans_nan_top, QUIET
        jz      signalling
        mov     trans_error, ERROR_QUIET_NAN
        ret
signalling:
        mov     trans_error, ERROR_DOMAIN
        fadd    one
        ret
_tosnan1 endp

; the sum of the two arguments, the one under the top a NaN, with that NaN's
; error
; @asm abi: it writes its caller's frame through ebp
trans_nan_under_top proc
        fxch    st(1)
        fstp    trans_nan
        fld     trans_nan
        test    trans_nan_top, QUIET
        jz      signalling
        mov     trans_error, ERROR_QUIET_NAN
        jmp     sum
signalling:
        mov     trans_error, ERROR_DOMAIN
sum:
        faddp   st(1), st
        ret
trans_nan_under_top endp

; the sum of two NaNs. the error is ERROR_QUIET_NAN where both are quiet, else
; ERROR_DOMAIN
; @asm abi: it writes its caller's frame through ebp
trans_nan_both proc
        fstp    trans_nan
        fld     trans_nan
        test    trans_nan_top, QUIET
        jz      signalling
        fxch    st(1)
        fstp    trans_nan
        fld     trans_nan
        test    trans_nan_top, QUIET
        jz      signalling
        mov     trans_error, ERROR_QUIET_NAN
        jmp     sum
signalling:
        mov     trans_error, ERROR_DOMAIN
sum:
        faddp   st(1), st
        ret
trans_nan_both endp

; the indefinite in place of two arguments, and of one. it is a domain error,
; unless trans_error holds an error already. the zero flag is clear where the
; top argument was negative
; @asm abi: it holds no return, and runs on into trans_return_indefinite
trans_return_indefinite_of_two proc
        fstp    st(0)
trans_return_indefinite_of_two endp

; @asm abi: it holds no return, and runs on into trans_set_domain_error
trans_return_indefinite proc
        fstp    st(0)
        fld     _indefinite
        cmp     trans_error, 0
        jg      test_sign
trans_return_indefinite endp

; @asm abi: it writes its caller's frame through ebp, and returns the zero flag
trans_set_domain_error proc
        mov     trans_error, ERROR_DOMAIN
test_sign::
        or      cl, cl
        ret
trans_set_domain_error endp

; the result, negated where the top argument was negative
; @asm abi: it takes the sign in cl
trans_negate_if_negative proc
        or      cl, cl
        jz      positive
        fchs
positive:
        ret
trans_negate_if_negative endp

        end
