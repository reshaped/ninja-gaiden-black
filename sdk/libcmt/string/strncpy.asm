        .386
        .model  flat, C

        include string.inc

        .code

; the arguments, once edi, esi and ebx are saved
to              textequ <dword ptr [esp + 16]>
from            textequ <dword ptr [esp + 20]>

; it copies bytes until from is aligned, and then words. a word that passes
; string.inc's zero test may hold the null, and its bytes are tested in
; order. past the null, it fills with nulls up to count bytes
; @asm operand: xor with -1, where the compiler uses not
strncpy proc
        mov     ecx, dword ptr [esp + 12]       ; count
        push    edi
        test    ecx, ecx
        jz      return_to
        push    esi
        push    ebx
        mov     ebx, ecx
        mov     esi, from
        test    esi, 3
        mov     edi, to
        jnz     copy_to_word
        shr     ecx, 2
        jnz     copy_words
        jmp     copy_tail

; a null copied here starts the fill
copy_to_word:
        mov     al, byte ptr [esi]
        add     esi, 1
        mov     byte ptr [edi], al
        add     edi, 1
        sub     ecx, 1
        jz      done
        test    al, al
        jz      fill_to_word
        test    esi, 3
        jnz     copy_to_word
        mov     ebx, ecx
        shr     ecx, 2
        jnz     copy_words

; ebx saved the remaining count when dword copying began. its low two bits give
; the trailing byte count
tail_count:
        and     ebx, 3
        jz      done
copy_tail:
        mov     al, byte ptr [esi]
        add     esi, 1
        mov     byte ptr [edi], al
        add     edi, 1
        test    al, al
        jz      fill_tail_next
        sub     ebx, 1
        jnz     copy_tail
done:
        mov     eax, to
        pop     ebx
        pop     esi
        pop     edi
        ret

; the null is copied, and al is 0. the fill goes by bytes until to is aligned,
; and then by words
fill_to_word:
        test    edi, 3
        jz      fill_aligned
fill_byte_to_word:
        mov     byte ptr [edi], al
        add     edi, 1
        sub     ecx, 1
        jz      done_fill
        test    edi, 3
        jnz     fill_byte_to_word
fill_aligned:
        mov     ebx, ecx
        shr     ecx, 2
        jnz     fill_words
fill_tail:
        mov     byte ptr [edi], al
        add     edi, 1
fill_tail_next:
        sub     ebx, 1
        jnz     fill_tail
        pop     ebx
        pop     esi
return_to:
        mov     eax, dword ptr [esp + 8]        ; to
        pop     edi
        ret

; a word that holds no null is stored whole. one that holds it is stored with
; the bytes after the null cleared
store_word:
        mov     dword ptr [edi], edx
        add     edi, 4
        sub     ecx, 1
        jz      tail_count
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
        jz      null_first
        test    dh, dh
        jz      null_second
        test    edx, 00ff0000h
        jz      null_third
        test    edx, 0ff000000h
        jnz     store_word
        mov     dword ptr [edi], edx
        jmp     word_stored
null_third:
        and     edx, 0000ffffh
        mov     dword ptr [edi], edx
        jmp     word_stored
null_second:
        and     edx, 000000ffh
        mov     dword ptr [edi], edx
        jmp     word_stored
null_first:
        xor     edx, edx
        mov     dword ptr [edi], edx
word_stored:
        add     edi, 4
        xor     eax, eax
        sub     ecx, 1
        jz      fill_rest
fill_words:
        xor     eax, eax
fill_word:
        mov     dword ptr [edi], eax
        add     edi, 4
        sub     ecx, 1
        jnz     fill_word
fill_rest:
        and     ebx, 3
        jnz     fill_tail
done_fill:
        mov     eax, to
        pop     ebx
        pop     esi
        pop     edi
        ret
strncpy endp

        end
