; the three entry points in trnsctrl.h share one implementation. it passes this
; in ecx for __thiscall, replaces the member address on the stack with the
; return address and jumps to the member. the member cleans up its own arguments
; and returns directly to the caller

        .386
        .model  flat, C
        option  prologue:none, epilogue:none
        .code

; @asm abi: empty entry point shares _CallMemberFunction0's address
_CallMemberFunction1 proc stdcall, object:dword, member:dword, from:dword
_CallMemberFunction1 endp

; @asm abi: empty entry point shares _CallMemberFunction0's address
_CallMemberFunction2 proc stdcall, object:dword, member:dword, from:dword,
        most_derived:dword
_CallMemberFunction2 endp

; @asm abi: move the return address and transfer control with a jump
_CallMemberFunction0 proc stdcall, object:dword, member:dword
        pop     eax
        pop     ecx
        xchg    eax, dword ptr [esp]
        jmp     eax
_CallMemberFunction0 endp

        end
