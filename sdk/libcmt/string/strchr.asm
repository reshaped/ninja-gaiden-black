; strstr shares this search path for single-character needles

        .386
        option  language:c, casemap:none

        include string.inc

; a segment of its own can align strchr to 16. the flat model's .code is aligned
; to 4
_TEXT   segment para public use32 'CODE'
        assume  cs:_TEXT, ds:nothing, es:nothing, ss:nothing

; the way out where byte_loop finds the character
; @asm abi: it pops the ebx that __from_strstr_to_strchr pushed
strchr_found_byte proc
        lea     eax, [edx - 1]
        pop     ebx
        ret
strchr_found_byte endp

        align   16

; @asm abi: it holds no return, and runs on into __from_strstr_to_strchr
strchr proc
        xor     eax, eax
        mov     al, byte ptr [esp + 8]
strchr endp

; eax holds the zero-extended search byte. read bytes until aligned, then scan
; dwords. apply the zero test from string.inc to each dword to find the
; terminator. xor with four copies of the search byte and repeat the test to
; find that byte
; @asm operand: xor with -1, where the compiler uses not
__from_strstr_to_strchr proc
        push    ebx
        mov     ebx, eax
        shl     eax, 8
        mov     edx, dword ptr [esp + 8]
        test    edx, 3
        jz      aligned
byte_loop:
        mov     cl, byte ptr [edx]
        add     edx, 1
        cmp     cl, bl
        je      strchr_found_byte
        test    cl, cl
        jz      not_found_ebx
        test    edx, 3
        jnz     byte_loop

; ebx is made four copies of the character
aligned:
        or      ebx, eax
        push    edi
        mov     eax, ebx
        shl     ebx, 16
        push    esi
        or      ebx, eax
word_loop:
        mov     ecx, dword ptr [edx]
        mov     edi, ZERO_TEST_ADD
        mov     eax, ecx
        mov     esi, edi
        xor     ecx, ebx
        add     esi, eax
        add     edi, ecx
        xor     ecx, -1
        xor     eax, -1
        xor     ecx, edi
        xor     eax, esi
        add     edx, 4
        and     ecx, ZERO_TEST_BITS
        jnz     has_character
        and     eax, ZERO_TEST_BITS
        jz      word_loop

; the word lacks the character and may hold a null. where only ZERO_TEST_TOP_BIT
; is set, its top byte is 0 or 80h, and the sum's top bit tells them apart
        and     eax, ZERO_TEST_LOW_BITS
        jnz     not_found
        and     esi, ZERO_TEST_TOP_BIT
        jnz     word_loop
not_found:
        pop     esi
        pop     edi
not_found_ebx:
        pop     ebx
        xor     eax, eax
        ret

; the word may hold the character. its bytes are tested in order, since a null
; before it ends the search
has_character:
        mov     eax, dword ptr [edx - 4]
        cmp     al, bl
        je      byte_0
        test    al, al
        jz      not_found
        cmp     ah, bl
        je      byte_1
        test    ah, ah
        jz      not_found
        shr     eax, 16
        cmp     al, bl
        je      byte_2
        test    al, al
        jz      not_found
        cmp     ah, bl
        je      byte_3
        test    ah, ah
        jz      not_found
        jmp     word_loop

byte_3:
        pop     esi
        pop     edi
        lea     eax, [edx - 1]
        pop     ebx
        ret
byte_2:
        lea     eax, [edx - 2]
        pop     esi
        pop     edi
        pop     ebx
        ret
byte_1:
        lea     eax, [edx - 3]
        pop     esi
        pop     edi
        pop     ebx
        ret
byte_0:
        lea     eax, [edx - 4]
        pop     esi
        pop     edi
        pop     ebx
        ret
__from_strstr_to_strchr endp

_TEXT   ends

        end
