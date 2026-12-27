; C locale implementation of _strnicmp

        .386
        option  language:c, casemap:none

; a segment of its own starts the routine on a multiple of 16. the flat model's
; .code is aligned to 4
_TEXT   segment para public use32 'CODE'
        assume  cs:_TEXT, ds:nothing, es:nothing, ss:nothing

; @asm operand: or of a register with itself, where the compiler uses test
__ascii_strnicmp proc uses edi esi ebx, a:ptr byte, b:ptr byte, count:dword
        mov     ecx, count
        or      ecx, ecx
        jz      done

        mov     esi, a
        mov     edi, b
        mov     bh, 'A'
        mov     bl, 'Z'
        mov     dh, 'a' - 'A'

        align   4
next:
        mov     ah, byte ptr [esi]
        or      ah, ah
        mov     al, byte ptr [edi]
        jz      ended
        or      al, al
        jz      ended
        add     esi, 1
        add     edi, 1
        cmp     ah, bh
        jb      a_lower
        cmp     ah, bl
        ja      a_lower
        add     ah, dh
a_lower:
        cmp     al, bh
        jb      b_lower
        cmp     al, bl
        ja      b_lower
        add     al, dh
b_lower:
        cmp     ah, al
        jne     differ
        sub     ecx, 1
        jnz     next

; the last pair read decides
ended:
        xor     ecx, ecx
        cmp     ah, al
        je      done
differ:
        mov     ecx, -1
        jb      done
        neg     ecx
done:
        mov     eax, ecx
        ret
__ascii_strnicmp endp

_TEXT   ends

        end
