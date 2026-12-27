; xnet_checksum: the ones' complement sum that IP's checksums invert, whose
; contract base.h gives. it adds 32 bits at a time with their carries,
; sixteen dwords a pass. at the end it folds the sum to 16 bits

        .686
        .xmm
        option  language:c, casemap:none
        option  prologue:none, epilogue:none

; the code goes into XNET, as section.h puts the library's C++ code. the
; segment is para so that xnet_checksum can be aligned to 16 bytes in it
XNET    segment para public use32 'CODE'
        assume  cs:XNET, ds:XNET, es:nothing, ss:nothing

; @asm abi: jumps into another procedure's body, which no compiled function
; makes. nothing calls the procedure: xnet_checksum's short branches come to
; its three jumps. fold and add_odd_word lie past such a branch's reach
xnet_checksum_exits proc
exit_add_odd_word::
        jmp     add_odd_word
exit_fold::
        jmp     fold
exit_add_last::
        jmp     add_last
xnet_checksum_exits endp

; the procedure declares its arguments for its stdcall name, and reaches them
; from esp, where they lie once ebx and esi are pushed
sum_arg         textequ <[esp + 12]>
data_arg        textequ <[esp + 16]>
cb_arg          textequ <[esp + 20]>

        align   16

; @asm opcode: prefetchnta
xnet_checksum proc stdcall, sum:dword, data:dword, cb:dword
        push    ebx
        push    esi
        mov     ecx, cb_arg
        sub     eax, eax
        test    ecx, ecx
        jz      exit_fold
        mov     esi, data_arg
        sub     edx, edx

; the sum reads words at even addresses. a first byte at an odd address is
; the high byte of its word, and fold swaps the sum's bytes back
        test    esi, 1
        jz      word_aligned
        mov     ah, [esi]
        inc     esi
        dec     ecx
        jz      exit_fold
word_aligned:
; ecx counts words from here. an odd last byte is the low byte of its word
        shr     ecx, 1
        jnc     even_count
        mov     al, [esi + ecx*2]
        jz      exit_fold
even_count:
        test    esi, 2
        jz      dword_aligned
        mov     dx, [esi]
        add     esi, 2
        add     eax, edx
        dec     ecx

; the count of words is pushed, for the odd word at the end. ecx then counts
; dwords. each adc adds, with the carry, the dword the step before loaded into
; edx. in the loop only adc changes the carry
dword_aligned:
        push    ecx
        shr     ecx, 1
        jz      exit_add_odd_word
        mov     edx, [esi]
        add     esi, 4
        dec     ecx
        jz      exit_add_last

; the initial partial pass loads the remainder after full groups of sixteen
; dwords. its count selects enter1 through enter15. back up esi by four bytes
; per skipped step. ecx holds the total pass count
        mov     ebx, ecx
        add     ecx, 15
        shr     ecx, 4
        and     ebx, 15
        jz      pass
        lea     esi, [esi + ebx*4 - 64]
        jmp     dword ptr entry_table[ebx*4]
pass:
; @hack spelling: explicit bytes keep the zero displacement on the first
; prefetchnta. the next one uses the mnemonic
        db      0Fh, 18h, 46h, 00h
        prefetchnta [esi + 32]
        adc     eax, edx
        mov     edx, [esi]
enter15:
        adc     eax, edx
        mov     edx, [esi + 4]
enter14:
        adc     eax, edx
        mov     edx, [esi + 8]
enter13:
        adc     eax, edx
        mov     edx, [esi + 12]
enter12:
        adc     eax, edx
        mov     edx, [esi + 16]
enter11:
        adc     eax, edx
        mov     edx, [esi + 20]
enter10:
        adc     eax, edx
        mov     edx, [esi + 24]
enter9:
        adc     eax, edx
        mov     edx, [esi + 28]
enter8:
        adc     eax, edx
        mov     edx, [esi + 32]
enter7:
        adc     eax, edx
        mov     edx, [esi + 36]
enter6:
        adc     eax, edx
        mov     edx, [esi + 40]
enter5:
        adc     eax, edx
        mov     edx, [esi + 44]
enter4:
        adc     eax, edx
        mov     edx, [esi + 48]
enter3:
        adc     eax, edx
        mov     edx, [esi + 52]
enter2:
        adc     eax, edx
        mov     edx, [esi + 56]
enter1:
        adc     eax, edx
        mov     edx, [esi + 60]
        lea     esi, [esi + 64]
        dec     ecx
        jnz     pass

; the last dword, then the last carry. mov leaves the carry, as xor would not
add_last::
        adc     eax, edx
        mov     edx, 0
        adc     eax, edx
add_odd_word::
        pop     ecx
        test    ecx, 1
        jz      fold
        add     ax, [esi]
        adc     eax, 0

; the 32-bit sum's halves added, with the carry from the low half into the high
fold::
        mov     ecx, eax
        ror     ecx, 16
        add     eax, ecx
        mov     ebx, data_arg
        shr     eax, 16
        test    ebx, 1
        jz      in_order
        ror     ax, 8
in_order:
        add     ax, sum_arg
        pop     esi
        adc     eax, 0
        pop     ebx
        ret     12

; index by the number of dwords in the partial pass. a full first pass starts at
; the label pass, so index 0 is unused
        align   4
entry_table dd  0, enter1, enter2, enter3, enter4, enter5, enter6, enter7
        dd      enter8, enter9, enter10, enter11, enter12, enter13, enter14, enter15
xnet_checksum endp

XNET    ends

        end
