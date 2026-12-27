        .386
        .model  flat, C
        .code

        extrn   __from_strstr_to_strchr:near

; the arguments, once edi, ebx and esi are saved
string          textequ <dword ptr [esp + 16]>
find            textequ <dword ptr [esp + 20]>

; it looks for find's first two characters a byte at a time, and then compares
; the rest. a find of one character goes on in strchr's code
; @asm abi: it passes __from_strstr_to_strchr the character in eax
strstr proc
        mov     ecx, dword ptr [esp + 8]        ; find, before any push
        push    edi
        push    ebx
        push    esi
        mov     dl, byte ptr [ecx]
        mov     edi, string
        test    dl, dl
        je      empty_find
        mov     dh, byte ptr [ecx + 1]
        test    dh, dh
        je      one_character

; edi is where the search starts
search:
        mov     esi, edi
        mov     ecx, find
        mov     al, byte ptr [edi]
        add     esi, 1
        cmp     al, dl
        je      first_found
        test    al, al
        je      not_found
next_character:
        mov     al, byte ptr [esi]
        add     esi, 1
compare_first:
        cmp     al, dl
        je      first_found
        test    al, al
        jne     next_character
not_found:
        pop     esi
        pop     ebx
        pop     edi
        xor     eax, eax
        ret

; the first character is at esi - 1, and the second has to follow
first_found:
        mov     al, byte ptr [esi]
        add     esi, 1
        cmp     al, dh
        jne     compare_first
        lea     edi, [esi - 1]

; from find's third character on, two a pass
compare_rest:
        mov     ah, byte ptr [ecx + 2]
        test    ah, ah
        je      found
        mov     al, byte ptr [esi]
        add     esi, 2
        cmp     al, ah
        jne     search
        mov     al, byte ptr [ecx + 3]
        test    al, al
        je      found
        mov     ah, byte ptr [esi - 1]
        add     ecx, 2
        cmp     al, ah
        je      compare_rest
        jmp     search

one_character:
        xor     eax, eax
        pop     esi
        pop     ebx
        pop     edi
        mov     al, dl
        jmp     __from_strstr_to_strchr

; edi is one past the start of the match
found:
        lea     eax, [edi - 1]
        pop     esi
        pop     ebx
        pop     edi
        ret

empty_find:
        mov     eax, edi
        pop     esi
        pop     ebx
        pop     edi
        ret
strstr endp

        end
