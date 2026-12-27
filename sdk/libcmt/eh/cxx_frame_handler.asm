; each C++ exception handler jumps here with FuncInfo in eax. this entry point
; forwards the _except_handler arguments to __InternalCxxFrameHandler and
; returns its result

        .386
        .model  flat, C
        option  prologue:none, epilogue:none

        extrn   __InternalCxxFrameHandler:near

        .code

exception_record        textequ <dword ptr [ebp + 8]>
registration            textequ <dword ptr [ebp + 12]>
context_record          textequ <dword ptr [ebp + 16]>
dispatcher_context      textequ <dword ptr [ebp + 20]>
; one stack slot holds FuncInfo and then the result
func_info               textequ <dword ptr [ebp - 4]>
result                  textequ <dword ptr [ebp - 4]>

; @asm opcode: cld
__CxxFrameHandler proc
        push    ebp
        mov     ebp, esp
        sub     esp, 4
        push    ebx
        push    esi
        push    edi
        cld
        mov     func_info, eax
        xor     eax, eax
        push    eax
        push    eax
        push    eax
        push    func_info
        push    dispatcher_context
        push    context_record
        push    registration
        push    exception_record
        call    __InternalCxxFrameHandler
        add     esp, 32
        mov     result, eax
        pop     edi
        pop     esi
        pop     ebx
        mov     eax, result
        mov     esp, ebp
        pop     ebp
        ret
__CxxFrameHandler endp

        end
