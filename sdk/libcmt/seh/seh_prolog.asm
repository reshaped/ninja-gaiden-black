; functions with __try share _SEH_prolog and _SEH_epilog when optimized for
; size. speed-optimized functions build the same frame inline

        .386
        .model  flat, C

        include seh.inc

        extrn   _except_handler3:near

; the frame, by the function's ebp: its registration in the four dwords below
; ebp, then the handler's EXCEPTION_POINTERS, and esp below the saved registers,
; which an __except block restores
registration            textequ <dword ptr [ebp - REGISTRATION_EBP]>
scope_table             textequ <dword ptr [ebp - REGISTRATION_EBP + REGISTRATION_SCOPE_TABLE]>
try_level               textequ <dword ptr [ebp - REGISTRATION_EBP + REGISTRATION_TRY_LEVEL]>
frame_esp               textequ <dword ptr [ebp - 24]>

        .code
        assume  fs:nothing

; the function calls it first, with the size of its locals pushed and then its
; scope table. the size counts the frame's two dwords below the registration
; too. the registration is linked at TRY_LEVEL_NONE, and ebx, esi and edi are
; saved below the locals. ecx and edx come back unchanged
; @asm abi: it returns with ebp set to its caller's frame, and with that frame
; left on the stack
_SEH_prolog proc
        push    offset _except_handler3
        mov     eax, dword ptr fs:__except_list
        push    eax

; the frame takes the place of the arguments and the return address: ebp goes
; over the size, the try level over the scope table, and the scope table over
; the return address, which moves below the saved registers
        mov     eax, dword ptr [esp + 16]
        mov     dword ptr [esp + 16], ebp
        lea     ebp, [esp + 16]
        sub     esp, eax
        push    ebx
        push    esi
        push    edi
        mov     eax, scope_table
        mov     frame_esp, esp
        push    eax
        mov     eax, try_level
        mov     try_level, TRY_LEVEL_NONE
        mov     scope_table, eax
        lea     eax, registration
        mov     dword ptr fs:__except_list, eax
        ret
_SEH_prolog endp

; the function calls it last, with esp where _SEH_prolog left it, and then
; returns. eax and edx come back unchanged, for the result
; @asm abi: it takes down its caller's frame
_SEH_epilog proc
        mov     ecx, registration
        mov     dword ptr fs:__except_list, ecx
        pop     ecx
        pop     edi
        pop     esi
        pop     ebx
        leave
        push    ecx
        ret
_SEH_epilog endp

        end
