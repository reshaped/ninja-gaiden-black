; two routines that C can't spell, one for the heap and one for the kernel's
; code segment

        .386p
        .model  flat, C
        option  prologue:none, epilogue:none
        .code

; @asm opcode: bsf
@RtlFindFirstSetRightMember@4 proc syscall
        bsf     eax, ecx
        ret
@RtlFindFirstSetRightMember@4 endp

; the code segment's selector, and its entry's offset in the table
CODE_SELECTOR   equ     8
FAR_JMP_OPCODE  equ     0eah

; @asm opcode: sgdt, and a far jmp
XapiChangeCodeSelectorLimit proc stdcall, descriptor_low:dword, \
        descriptor_high:dword
        mov     ecx, [esp + 4]
        mov     edx, [esp + 8]
; the table's limit and base go over the arguments, with the base at [esp + 8]
        sgdt    fword ptr [esp + 6]
        mov     eax, [esp + 8]
        cli
        xchg    [eax + CODE_SELECTOR], ecx
        xchg    [eax + CODE_SELECTOR + 4], edx
        sti
; a far jmp to reload, which loads cs from the changed entry. a flat object has
; no spelling for one, so its bytes are written out
        db      FAR_JMP_OPCODE
        dd      offset reload
        dw      CODE_SELECTOR
reload:
        mov     eax, ecx        ; the entry replaced, in edx:eax
        ret     8
XapiChangeCodeSelectorLimit endp

        end
