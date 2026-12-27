; signed and unsigned 64-bit multiplication share this helper. it pops both
; operands and returns the low 64 bits of the product in edx:eax

        .386
        .model  flat, C
        .code

; @asm abi: it takes its arguments off the stack under a plain C name, where
; __stdcall would end the name in @16
_allmul proc
; the first factor is at [esp + 4], and the second at [esp + 12]
        mov     eax, dword ptr [esp + 8]
        mov     ecx, dword ptr [esp + 16]
        or      ecx, eax
        mov     ecx, dword ptr [esp + 12]
        jnz     long_operands

; both high halves are 0
        mov     eax, dword ptr [esp + 4]
        mul     ecx
        ret     16

; multiply the low dwords and add the low dword of each cross product to the
; high dword of that result. after pushing ebx the factors start at [esp + 8]
; and [esp + 16]
long_operands:
        push    ebx
        mul     ecx
        mov     ebx, eax
        mov     eax, dword ptr [esp + 8]
        mul     dword ptr [esp + 20]
        add     ebx, eax
        mov     eax, dword ptr [esp + 8]
        mul     ecx
        add     edx, ebx
        pop     ebx
        ret     16
_allmul endp

        end
