; the function table arrives in edx. _ctrandisp1 and _ctrandisp2 take doubles on
; the stack. _cintrindisp1 and _cintrindisp2 use the x87 stack. all four build
; the dispatcher frame defined in trans.inc

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _trandisp1:near
        extrn   _trandisp2:near
        extrn   _87except:near
        extrn   _matherr_flag:dword

; nonzero to skip the error handling. nothing sets it
        extrn   __fastflag:dword

_fload          proto   x:qword

; as in trans.h
D_EXPONENT      equ     HIGH_EXPONENT shr 16

        .const

largest         dq      1.7976931348623157e+308
least_normal    dq      2.2250738585072014e-308
scale_down      dq      -1536.0
scale_up        dq      1536.0
infinity        dq      7ff0000000000000r
zero            dq      0.0

        .code

; where _matherr_flag is 0, the arguments are kept for _matherr before the
; function takes them off the x87 stack
; @asm opcode: fstcw
_cintrindisp2 proc uses ebx
        local   frame[TRANS_FRAME_SIZE]:byte

        fstcw   trans_saved_cw
        fwait
        cmp     _matherr_flag, 0
        je      keep_arguments
dispatch:
        call    _trandisp2
        or      trans_flags, TRANS_ON_X87 or TRANS_TWO
        call    trans_exit
        ret
keep_arguments:
        fxch    st(1)
        fst     trans_exception_arg1
        fxch    st(1)
        fst     trans_exception_arg2
        jmp     dispatch
_cintrindisp2 endp

; @asm opcode: fstcw
_cintrindisp1 proc uses ebx
        local   frame[TRANS_FRAME_SIZE]:byte

        fstcw   trans_saved_cw
        cmp     _matherr_flag, 0
        je      keep_argument
dispatch:
        call    _trandisp1
        or      trans_flags, TRANS_ON_X87
        and     trans_flags, not TRANS_TWO
        call    trans_exit
        ret
keep_argument:
        fst     trans_exception_arg1
        jmp     dispatch
_cintrindisp1 endp

; @asm opcode: fstcw
_ctrandisp2 proc uses ebx, x:qword, y:qword
        local   frame[TRANS_FRAME_SIZE]:byte

        invoke  _fload, x
        invoke  _fload, y
        fstcw   trans_saved_cw
        or      trans_flags, TRANS_TWO
        mov     trans_unk_8f, 1
        call    _trandisp2
        call    trans_exit_from_stack
        ret
_ctrandisp2 endp

; the way out for arguments that came on the stack, where they still are
; @asm abi: it holds no return, and runs on into trans_exit
trans_exit_from_stack proc
        and     trans_flags, not TRANS_ON_X87
trans_exit_from_stack endp

; _ctrandisp1's and _ctrandisp2's arguments
stack_x         textequ <[ebp + 8]>
stack_y         textequ <[ebp + 16]>

; the way out, which reports the error in trans_error. a result out of range is
; scaled by 2 to the 1536th for _87except, and made a zero or an infinity where
; it is still out of range. an inexact result that trans_error doesn't name is
; reported only where the caller's control word unmasks the exception
; @asm opcode: fscale and fldcw
trans_exit proc
        cmp     __fastflag, 0
        jnz     restore
        fst     trans_result
        mov     al, trans_error
        or      al, al
        jz      test_inexact
        cmp     al, CHECK_OVERFLOW
        je      test_overflow
        cmp     al, CHECK_RANGE
        je      test_range
; never taken, since 0 went to test_inexact
        or      al, al
        jz      restore
        movsx   eax, al
        mov     trans_exception_type, eax
        jmp     report
test_inexact:
        mov     ax, trans_saved_cw
        and     ax, IEM_INEXACT
        jnz     restore
        fstsw   ax
        and     ax, ISW_INEXACT
        jz      restore
        mov     trans_exception_type, ERROR_INEXACT
        jmp     report
restore:
        fldcw   trans_saved_cw
        fwait
        ret

test_range:
        mov     ax, trans_result_top
        and     ax, D_EXPONENT
        or      ax, ax
        jz      underflow
        cmp     ax, D_EXPONENT
        je      overflow
        jmp     test_inexact
test_overflow:
        mov     ax, trans_result_top
        and     ax, D_EXPONENT
        cmp     ax, D_EXPONENT
        je      overflow
        jmp     test_inexact

underflow:
        mov     trans_exception_type, ERROR_UNDERFLOW
        fld     scale_up
        fxch    st(1)
        fscale
        fstp    st(1)
        fld     st(0)
        fabs
        fcomp   least_normal
        fstsw   ax
        sahf
        jae     report
        fmul    zero
        jmp     report
overflow:
        mov     trans_exception_type, ERROR_OVERFLOW
        fld     scale_down
        fxch    st(1)
        fscale
        fstp    st(1)
        fld     st(0)
        fabs
        fcomp   largest
        fstsw   ax
        sahf
        jbe     report
        fmul    infinity

report:
        push    esi
        push    edi
        mov     ebx, trans_table
        inc     ebx
        mov     trans_exception_name, ebx
        test    trans_flags, TRANS_ON_X87
; @bug uninitialized: arguments that came on the x87 stack are kept only where
; _matherr_flag is 0, which it never is. an exception that _87except raises then
; carries operands that nothing set
        jnz     have_arguments
        cld
        lea     esi, stack_x
        lea     edi, trans_exception_arg1
        movsd
        movsd
        cmp     byte ptr [ebx + TABLE_ARGUMENTS - TABLE_NAME], 1
        je      have_arguments
        lea     esi, stack_y
        lea     edi, trans_exception_arg2
        movsd
        movsd
have_arguments:
        fstp    trans_exception_result
        lea     eax, trans_exception
        lea     ebx, trans_saved_cw
        push    ebx
        push    eax
        mov     ebx, trans_table
        mov     al, byte ptr [ebx + TABLE_OPERATION]
        movsx   eax, al
        push    eax
        call    _87except
        add     esp, 12
        pop     edi
        pop     esi
        fld     trans_exception_result
        jmp     restore
trans_exit endp

; @asm opcode: fstcw
_ctrandisp1 proc uses ebx, x:qword
        local   frame[TRANS_FRAME_SIZE]:byte

        invoke  _fload, x
        fstcw   trans_saved_cw
        and     trans_flags, not TRANS_TWO
        call    _trandisp1
        call    trans_exit_from_stack
        ret
_ctrandisp1 endp

x_top           textequ <word ptr x + 6>
x_high          textequ <dword ptr x + 4>
x_low           textequ <dword ptr x>
extended_top    textequ <word ptr extended + 8>
extended_high   textequ <dword ptr extended + 4>
extended_low    textequ <dword ptr extended>

; loads x onto the x87 stack. an infinity or a NaN goes as an 80-bit number, so
; that a signalling NaN raises nothing
; @asm operand: an 80-bit fld, a width the compiler gives no C type
_fload proc uses ebx, x:qword
        local   extended:tbyte

        mov     ax, x_top
        mov     bx, ax
        and     ax, D_EXPONENT
        cmp     ax, D_EXPONENT
        jne     ordinary
        or      bx, EXTENDED_EXPONENT shr 16
        mov     extended_top, bx
        mov     eax, x_high
        mov     ebx, x_low
        shld    eax, ebx, EXTENDED_SHIFT
        mov     extended_high, eax
; @bug logic: only the high dword shifts. the low bits of a NaN sit
; EXTENDED_SHIFT places too low on input and stay there in the result
        mov     extended_low, ebx
        fld     extended
        jmp     loaded
ordinary:
        fld     x
loaded:
        ret
_fload endp

        end
