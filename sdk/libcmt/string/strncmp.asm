; strncmp, whose result is always -1, 0 or 1

        .386
        .model  flat, C
        .code

a               textequ <dword ptr [ebp + 8]>
b               textequ <dword ptr [ebp + 12]>
count           textequ <dword ptr [ebp + 16]>

; repe cmpsb doesn't stop at a null, so a is measured first
; @asm opcode: jecxz
strncmp proc
        push    ebp
        mov     ebp, esp
        push    edi
        push    esi
        push    ebx

        mov     ecx, count
        jecxz   done

; ecx becomes the length of a with its null, count at most
        mov     ebx, ecx
        mov     edi, a
        mov     esi, edi
        xor     eax, eax
        repne   scasb
        neg     ecx
        add     ecx, ebx

        mov     edi, esi
        mov     esi, b
        repe    cmpsb

; compare the last two bytes as b against a. if b is larger, NOT turns 0
; into -1. if b is smaller, NOT turns -2 into 1. equal bytes skip NOT
        mov     al, byte ptr [esi - 1]
        xor     ecx, ecx
        cmp     al, byte ptr [edi - 1]
        ja      complement
        je      done
        sub     ecx, 2
complement:
        not     ecx
done:
        mov     eax, ecx
        pop     ebx
        pop     esi
        pop     edi
        leave
        ret
strncmp endp

        end
