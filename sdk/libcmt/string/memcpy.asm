; memcpy and memmove share one implementation that supports overlapping ranges

        .386
        .model  flat, C
        .code

to              textequ <dword ptr [ebp + 8]>
from            textequ <dword ptr [ebp + 12]>
count           textequ <dword ptr [ebp + 16]>

; minimum dwords for rep movsd. shorter copies use a jump table
REP_WORDS_MIN   equ     8

; @asm abi: memmove shares the entry address of memcpy
memmove proc
memmove endp

; copy backward if the destination starts inside the source range. in either
; direction, copy up to three bytes to align the destination, then whole dwords
; and any remaining bytes
; @asm opcode: std
memcpy proc
        push    ebp
        mov     ebp, esp
        push    edi
        push    esi
        mov     esi, from
        mov     ecx, count
        mov     edi, to
        mov     eax, ecx
        mov     edx, ecx
        add     eax, esi
        cmp     edi, esi
        jbe     copy_up
        cmp     edi, eax
        jb      copy_down

; forward copy. the low two bits of edx count bytes after the last dword
copy_up:
        test    edi, 3
        jnz     align_up
        shr     ecx, 2
        and     edx, 3
        cmp     ecx, REP_WORDS_MIN
        jb      words_up
        rep     movsd
        jmp     dword ptr trail_up_table[edx * 4]

; eax holds the destination offset from a dword boundary. for counts below four,
; ecx holds the count minus four, so index the trailing byte table from its end
align_up:
        mov     eax, edi
        mov     edx, 3
        sub     ecx, 4
        jb      bytes_up
        and     eax, 3
        add     ecx, eax
        jmp     dword ptr lead_up_table[eax * 4 - 4]

bytes_up:
        jmp     dword ptr trail_up_table[ecx * 4 + 16]

        align   4
words_up:
        jmp     dword ptr words_up_table[ecx * 4]

        align   4
lead_up_table   dd      lead_up_3, lead_up_2, lead_up_1

; copy three bytes to align the destination before copying dwords
lead_up_3:
        and     edx, ecx
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        mov     al, byte ptr [esi + 1]
        mov     byte ptr [edi + 1], al
        mov     al, byte ptr [esi + 2]
        shr     ecx, 2
        mov     byte ptr [edi + 2], al
        add     esi, 3
        add     edi, 3
        cmp     ecx, REP_WORDS_MIN
        jb      words_up
        rep     movsd
        jmp     dword ptr trail_up_table[edx * 4]

        align   4
lead_up_2:
        and     edx, ecx
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        mov     al, byte ptr [esi + 1]
        shr     ecx, 2
        mov     byte ptr [edi + 1], al
        add     esi, 2
        add     edi, 2
        cmp     ecx, REP_WORDS_MIN
        jb      words_up
        rep     movsd
        jmp     dword ptr trail_up_table[edx * 4]

        align   4
lead_up_1:
        and     edx, ecx
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        add     esi, 1
        shr     ecx, 2
        add     edi, 1
        cmp     ecx, REP_WORDS_MIN
        jb      words_up
        rep     movsd
        jmp     dword ptr trail_up_table[edx * 4]

; jump table for zero to seven dwords
        align   4
words_up_table  dd      words_up_0, words_up_1, words_up_2, words_up_3
                dd      words_up_4, words_up_5, words_up_6, words_up_7

words_up_7:
        mov     eax, dword ptr [esi + ecx * 4 - 28]
        mov     dword ptr [edi + ecx * 4 - 28], eax
words_up_6:
        mov     eax, dword ptr [esi + ecx * 4 - 24]
        mov     dword ptr [edi + ecx * 4 - 24], eax
words_up_5:
        mov     eax, dword ptr [esi + ecx * 4 - 20]
        mov     dword ptr [edi + ecx * 4 - 20], eax
words_up_4:
        mov     eax, dword ptr [esi + ecx * 4 - 16]
        mov     dword ptr [edi + ecx * 4 - 16], eax
words_up_3:
        mov     eax, dword ptr [esi + ecx * 4 - 12]
        mov     dword ptr [edi + ecx * 4 - 12], eax
words_up_2:
        mov     eax, dword ptr [esi + ecx * 4 - 8]
        mov     dword ptr [edi + ecx * 4 - 8], eax
words_up_1:
        mov     eax, dword ptr [esi + ecx * 4 - 4]
        mov     dword ptr [edi + ecx * 4 - 4], eax
        lea     eax, [ecx * 4]
        add     esi, eax
        add     edi, eax
words_up_0:
        jmp     dword ptr trail_up_table[edx * 4]

; trailing bytes after the last dword
        align   4
trail_up_table  dd      trail_up_0, trail_up_1, trail_up_2, trail_up_3

trail_up_0:
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_up_1:
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_up_2:
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        mov     al, byte ptr [esi + 1]
        mov     byte ptr [edi + 1], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_up_3:
        mov     al, byte ptr [esi]
        mov     byte ptr [edi], al
        mov     al, byte ptr [esi + 1]
        mov     byte ptr [edi + 1], al
        mov     al, byte ptr [esi + 2]
        mov     byte ptr [edi + 2], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

; backward copy. esi and edi point at the final dword of each range
        align   4
copy_down:
        lea     esi, [esi + ecx - 4]
        lea     edi, [edi + ecx - 4]
        test    edi, 3
        jnz     align_down
        shr     ecx, 2
        and     edx, 3
        cmp     ecx, REP_WORDS_MIN
        jb      words_down
        std
        rep     movsd
        cld
        jmp     dword ptr trail_down_table[edx * 4]

; index backward from the end of the table using the negated count
        align   4
words_down:
        neg     ecx
        jmp     dword ptr words_down_table[ecx * 4 + 28]

        align   4
align_down:
        mov     eax, edi
        mov     edx, 3
        cmp     ecx, 4
        jb      bytes_down
        and     eax, 3
        sub     ecx, eax
        jmp     dword ptr lead_down_table[eax * 4 - 4]

bytes_down:
        jmp     dword ptr trail_down_table[ecx * 4]

        align   4
lead_down_table dd      lead_down_1, lead_down_2, lead_down_3

; copy one byte backward to align the destination before copying dwords
lead_down_1:
        mov     al, byte ptr [esi + 3]
        and     edx, ecx
        mov     byte ptr [edi + 3], al
        sub     esi, 1
        shr     ecx, 2
        sub     edi, 1
        cmp     ecx, REP_WORDS_MIN
        jb      words_down
        std
        rep     movsd
        cld
        jmp     dword ptr trail_down_table[edx * 4]

        align   4
lead_down_2:
        mov     al, byte ptr [esi + 3]
        and     edx, ecx
        mov     byte ptr [edi + 3], al
        mov     al, byte ptr [esi + 2]
        shr     ecx, 2
        mov     byte ptr [edi + 2], al
        sub     esi, 2
        sub     edi, 2
        cmp     ecx, REP_WORDS_MIN
        jb      words_down
        std
        rep     movsd
        cld
        jmp     dword ptr trail_down_table[edx * 4]

        align   4
lead_down_3:
        mov     al, byte ptr [esi + 3]
        and     edx, ecx
        mov     byte ptr [edi + 3], al
        mov     al, byte ptr [esi + 2]
        mov     byte ptr [edi + 2], al
        mov     al, byte ptr [esi + 1]
        shr     ecx, 2
        mov     byte ptr [edi + 1], al
        sub     esi, 3
        sub     edi, 3
        cmp     ecx, REP_WORDS_MIN
        jb      words_down
        std
        rep     movsd
        cld
        jmp     dword ptr trail_down_table[edx * 4]

; jump table for seven down to zero dwords
        align   4
words_down_table dd     words_down_7, words_down_6, words_down_5, words_down_4
                 dd     words_down_3, words_down_2, words_down_1, words_down_0

words_down_7:
        mov     eax, dword ptr [esi + ecx * 4 + 28]
        mov     dword ptr [edi + ecx * 4 + 28], eax
words_down_6:
        mov     eax, dword ptr [esi + ecx * 4 + 24]
        mov     dword ptr [edi + ecx * 4 + 24], eax
words_down_5:
        mov     eax, dword ptr [esi + ecx * 4 + 20]
        mov     dword ptr [edi + ecx * 4 + 20], eax
words_down_4:
        mov     eax, dword ptr [esi + ecx * 4 + 16]
        mov     dword ptr [edi + ecx * 4 + 16], eax
words_down_3:
        mov     eax, dword ptr [esi + ecx * 4 + 12]
        mov     dword ptr [edi + ecx * 4 + 12], eax
words_down_2:
        mov     eax, dword ptr [esi + ecx * 4 + 8]
        mov     dword ptr [edi + ecx * 4 + 8], eax
words_down_1:
        mov     eax, dword ptr [esi + ecx * 4 + 4]
        mov     dword ptr [edi + ecx * 4 + 4], eax
        lea     eax, [ecx * 4]
        add     esi, eax
        add     edi, eax
words_down_0:
        jmp     dword ptr trail_down_table[edx * 4]

; remaining bytes before the first dword
        align   4
trail_down_table dd     trail_down_0, trail_down_1, trail_down_2, trail_down_3

trail_down_0:
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_down_1:
        mov     al, byte ptr [esi + 3]
        mov     byte ptr [edi + 3], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_down_2:
        mov     al, byte ptr [esi + 3]
        mov     byte ptr [edi + 3], al
        mov     al, byte ptr [esi + 2]
        mov     byte ptr [edi + 2], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret

        align   4
trail_down_3:
        mov     al, byte ptr [esi + 3]
        mov     byte ptr [edi + 3], al
        mov     al, byte ptr [esi + 2]
        mov     byte ptr [edi + 2], al
        mov     al, byte ptr [esi + 1]
        mov     byte ptr [edi + 1], al
        mov     eax, to
        pop     esi
        pop     edi
        leave
        ret
memcpy endp

        end
