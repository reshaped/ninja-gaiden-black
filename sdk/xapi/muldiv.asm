; MulDiv handles each sign combination separately. it rounds the absolute
; product by adding half the denominator before division. the quotient magnitude
; must fit in 31 bits

        .386
        .model  flat, C
        option  prologue:none, epilogue:none
        .code

; @asm operand: div of a 64-bit dividend, for which the compiler calls _aulldiv
MulDiv proc stdcall, number:dword, numerator:dword, denominator:dword
        mov     eax, [esp + 4]
        or      eax, eax
        js      negative_number
        mov     edx, [esp + 8]
        or      edx, edx
        js      negative_numerator
        mul     edx
        mov     ecx, [esp + 12]
        or      ecx, ecx
        js      negative_denominator
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        cmp     edx, [esp + 12]
        jae     overflow
        div     dword ptr [esp + 12]
        or      eax, eax
        js      overflow
        ret     12

overflow:
        xor     eax, eax
        dec     eax
        ret     12

negative_number:
        neg     eax
        mov     edx, [esp + 8]
        or      edx, edx
        js      both_negative
        mul     edx
        mov     ecx, [esp + 12]
        or      ecx, ecx
        js      number_and_denominator_negative
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        cmp     edx, [esp + 12]
        jae     overflow_negative_number
        div     dword ptr [esp + 12]
        neg     eax
        jg      overflow_negative_number
        ret     12

; the number and the numerator are negative, and the denominator isn't
both_negative:
        neg     edx
        mul     edx
        mov     ecx, [esp + 12]
        or      ecx, ecx
        js      all_negative
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        cmp     edx, [esp + 12]
        jae     overflow_negative_number
        div     dword ptr [esp + 12]
        or      eax, eax
        js      overflow_negative_number
        ret     12

overflow_negative_number:
        xor     eax, eax
        dec     eax
        ret     12

; @bug arithmetic: for a negative denominator, sar halves its magnitude as a
; signed dword. a magnitude of 0x80000000 adds 0xc0000000 in place of 0x40000000
; and makes the quotient's magnitude one too large
number_and_denominator_negative:
        neg     ecx
        push    ecx
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        pop     ecx
        cmp     edx, ecx
        jae     overflow_negative_number
        div     ecx
        or      eax, eax
        js      overflow_negative_number
        ret     12

all_negative:
        neg     ecx
        push    ecx
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        pop     ecx
        cmp     edx, ecx
        jae     overflow_negative_number
        div     ecx
        neg     eax
        jg      overflow_negative_number
        ret     12

; the numerator is negative, and the number isn't
negative_numerator:
        neg     edx
        mul     edx
        mov     ecx, [esp + 12]
        or      ecx, ecx
        js      numerator_and_denominator_negative
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        cmp     edx, [esp + 12]
        jae     overflow_negative_numerator
        div     dword ptr [esp + 12]
        neg     eax
        jg      overflow_negative_numerator
        ret     12

overflow_negative_numerator:
        xor     eax, eax
        dec     eax
        ret     12

numerator_and_denominator_negative:
        neg     ecx
        push    ecx
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        pop     ecx
        cmp     edx, ecx
        jae     overflow_negative_numerator
        div     ecx
        or      eax, eax
; either tail serves, as both return -1
        js      overflow_negative_number
        ret     12

; the denominator alone is negative
negative_denominator:
        neg     ecx
        push    ecx
        sar     ecx, 1
        add     eax, ecx
        adc     edx, 0
        pop     ecx
        cmp     edx, ecx
        jae     overflow_negative_numerator
        div     ecx
        neg     eax
        jg      overflow_negative_numerator
        ret     12
MulDiv endp

        end
