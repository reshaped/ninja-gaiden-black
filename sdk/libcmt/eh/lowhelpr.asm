; invoke a catch or unwind funclet as declared in trnsctrl.h

        .386
        .model  flat, C
        option  prologue:none, epilogue:none

        extrn   _NLG_Notify1:near

        .code

; as in ehdata.h
EH_REGISTRATION_EBP             equ     12
; as in trnsctrl.h
EH_CATCH_NOTIFY                 equ     100h
; replaces EH_CATCH_NOTIFY after the catch block returns
EH_CATCH_DONE_NOTIFY            equ     2

; the one local: the ebp the funclet runs with
funclet_ebp             textequ <dword ptr [ebp - 4]>

; @asm abi: it runs the funclet with the ebp of node's function
_CallSettingFrame proc stdcall, funclet:dword, node:dword, notify_code:dword
        push    ebp
        mov     ebp, esp
        sub     esp, 4
        push    ebx
        push    ecx
        mov     eax, node
        add     eax, EH_REGISTRATION_EBP
        mov     funclet_ebp, eax
        mov     eax, funclet
        push    ebp
        push    notify_code
        mov     ecx, notify_code
        mov     ebp, funclet_ebp
        call    _NLG_Notify1
        push    esi
        push    edi
        call    eax
        pop     edi
        pop     esi
; _NLG_Notify1 records the funclet's ebp. restore this routine's ebp just long
; enough to read notify_code
        mov     ebx, ebp
        pop     ebp
        mov     ecx, notify_code
        push    ebp
        mov     ebp, ebx
        cmp     ecx, EH_CATCH_NOTIFY
        jne     notify
        mov     ecx, EH_CATCH_DONE_NOTIFY
notify:
        push    ecx
        call    _NLG_Notify1
        pop     ebp
        pop     ecx
        pop     ebx
        leave
        ret     12
_CallSettingFrame endp

        end
