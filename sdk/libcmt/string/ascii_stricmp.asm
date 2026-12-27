; C locale implementation of _stricmp

        .386
        option  language:c, casemap:none

; a segment of its own starts the routine on a multiple of 16. the flat model's
; .code is aligned to 4
_TEXT   segment para public use32 'CODE'
        assume  cs:_TEXT, ds:nothing, es:nothing, ss:nothing

; @asm operand: or of a register with itself, where the compiler uses test
__ascii_stricmp proc uses edi esi ebx, a:ptr byte, b:ptr byte
        mov     esi, b
        mov     edi, a
        mov     al, 0ffh

; al holds the last character compared, or 0ffh before the first. where it is
; the null, the strings are equal
        align   4
next:
        or      al, al
        jz      done
        mov     al, byte ptr [esi]
        add     esi, 1
        mov     ah, byte ptr [edi]
        add     edi, 1
        cmp     ah, al
        je      next

; the characters differ, so each from A to Z is made lower case
        sub     al, 'A'
        cmp     al, 'Z' - 'A' + 1
        sbb     cl, cl
        and     cl, 'a' - 'A'
        add     al, cl
        add     al, 'A'
        xchg    ah, al
        sub     al, 'A'
        cmp     al, 'Z' - 'A' + 1
        sbb     cl, cl
        and     cl, 'a' - 'A'
        add     al, cl
        add     al, 'A'
        cmp     al, ah
        je      next

; -1 where a's character is below b's, else 1
        sbb     al, al
        sbb     al, -1
done:
        movsx   eax, al
        ret
__ascii_stricmp endp

_TEXT   ends

        end
