; shared _87except calls for acos, asin and pow. eax holds the error, ecx the
; function name, edx the operation and the x87 stack the result. the stack above
; the return address holds the caller's control word, the outer return address
; and double arguments. the helpers restore the control word and return the
; result on the x87 stack

        .386
        .387
        .model  flat, C

        include trans.inc

        extrn   _87except:near

; math.h's struct _exception
math_exception  struct
        kind            dd      ?
        function_name   dd      ?
        arg1            dq      ?
        arg2            dq      ?
        retval          dq      ?
math_exception  ends

        .code

; @asm abi: it goes on in the middle of _startOneArgErrorHandling, in the same
; frame
_startTwoArgErrorHandling proc saved_cw:dword, return_address:dword, arg1:qword, arg2:qword
        local   exception:math_exception

        mov     exception.kind, eax
        mov     eax, dword ptr arg2
        mov     dword ptr exception.arg2, eax
        mov     eax, dword ptr arg2 + 4
        mov     dword ptr exception.arg2 + 4, eax
        jmp     have_second
_startTwoArgErrorHandling endp

; the second argument is left unset. _87except reads it only for atan2, fmod and
; pow
; @asm opcode: fldcw
_startOneArgErrorHandling proc saved_cw:dword, return_address:dword, arg1:qword
        local   exception:math_exception

        mov     exception.kind, eax
have_second::
        fstp    exception.retval
        mov     exception.function_name, ecx
        mov     eax, dword ptr arg1
        mov     ecx, dword ptr arg1 + 4
        mov     dword ptr exception.arg1, eax
        mov     dword ptr exception.arg1 + 4, ecx
        lea     eax, saved_cw
        lea     ecx, exception
        push    eax
        push    ecx
        push    edx
        call    _87except
        add     esp, 12
        fld     exception.retval
        cmp     word ptr saved_cw, CW_DEFAULT
        je      restored
        fldcw   word ptr saved_cw
restored:
        ret
_startOneArgErrorHandling endp

        end
