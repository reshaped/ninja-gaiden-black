        .386
        .model  flat, C

        include string.inc

        .code

; find the destination terminator and start copying the source there. both loops
; read bytes until aligned and then dwords. when the test in string.inc flags a
; possible null, check the bytes in order
; @asm operand: xor with -1, where the compiler uses not
strncat proc
        mov     ecx, dword ptr [esp + 12]       ; count
        push    edi
        test    ecx, ecx
        jz      return_to

        mov     edi, dword ptr [esp + 8]        ; to
        push    esi
        test    edi, 3
        push    ebx
        jz      find_end_words

find_end_bytes:
        mov     al, byte ptr [edi]
        add     edi, 1
        test    al, al
        jz      end_back_1
        test    edi, 3
        jnz     find_end_bytes
find_end_words:
        mov     eax, dword ptr [edi]
        mov     edx, ZERO_TEST_ADD
        add     edx, eax
        xor     eax, -1
        xor     eax, edx
        add     edi, 4
        test    eax, ZERO_TEST_BITS
        jz      find_end_words
        mov     eax, dword ptr [edi - 4]
        test    al, al
        jz      end_back_4
        test    ah, ah
        jz      end_back_3
        test    eax, 00ff0000h
        jz      end_back_2
        test    eax, 0ff000000h
        jnz     find_end_words
end_back_1:
        sub     edi, 1
        jmp     copy
end_back_2:
        sub     edi, 2
        jmp     copy
end_back_3:
        sub     edi, 3
        jmp     copy
end_back_4:
        sub     edi, 4

; edi points at the null of to
copy:
        mov     esi, dword ptr [esp + 20]       ; from
        test    esi, 3
        jnz     copy_to_boundary
        mov     ebx, ecx
        shr     ecx, 2
        jnz     copy_words
        jmp     copy_tail

copy_to_boundary:
        mov     dl, byte ptr [esi]
        add     esi, 1
        test    dl, dl
        jz      put_null
        mov     byte ptr [edi], dl
        add     edi, 1
        sub     ecx, 1
        jz      put_last_null
        test    esi, 3
        jnz     copy_to_boundary
        mov     ebx, ecx
        shr     ecx, 2
        jnz     copy_words

; ebx saved the remaining count when dword copying began. its low two bits give
; the trailing byte count
copy_tail:
        mov     ecx, ebx
        and     ecx, 3
        jz      put_last_null
copy_tail_byte:
        mov     dl, byte ptr [esi]
        add     esi, 1
        mov     byte ptr [edi], dl
        add     edi, 1
        test    dl, dl
        jz      finished
        sub     ecx, 1
        jnz     copy_tail_byte
put_last_null:
        mov     byte ptr [edi], cl
finished:
        pop     ebx
        pop     esi
return_to:
        mov     eax, dword ptr [esp + 8]        ; to
        pop     edi
        ret

put_null:
        mov     byte ptr [edi], dl
        mov     eax, dword ptr [esp + 16]       ; to
        pop     ebx
        pop     esi
        pop     edi
        ret

; store a complete dword unless it contains a null. then copy only through the
; first null, including that byte
store_word:
        mov     dword ptr [edi], edx
        add     edi, 4
        sub     ecx, 1
        jz      copy_tail
copy_words:
        mov     edx, ZERO_TEST_ADD
        mov     eax, dword ptr [esi]
        add     edx, eax
        xor     eax, -1
        xor     eax, edx
        mov     edx, dword ptr [esi]
        add     esi, 4
        test    eax, ZERO_TEST_BITS
        jz      store_word
        test    dl, dl
        jz      put_null
        test    dh, dh
        jz      null_second
        test    edx, 00ff0000h
        jz      null_third
        test    edx, 0ff000000h
        jnz     store_word
        mov     dword ptr [edi], edx
        mov     eax, dword ptr [esp + 16]       ; to
        pop     ebx
        pop     esi
        pop     edi
        ret
null_third:
        mov     word ptr [edi], dx
        xor     edx, edx
        mov     eax, dword ptr [esp + 16]       ; to
        mov     byte ptr [edi + 2], dl
        pop     ebx
        pop     esi
        pop     edi
        ret
null_second:
        mov     word ptr [edi], dx
        mov     eax, dword ptr [esp + 16]       ; to
        pop     ebx
        pop     esi
        pop     edi
        ret
strncat endp

        end
