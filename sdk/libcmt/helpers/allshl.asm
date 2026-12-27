; variable 64-bit left shift of edx:eax by cl. counts of 64 or more return zero

        .386
        .model  flat, C
        .code

; @asm operand: shld by cl, where the compiler gives it only a constant count
_allshl proc
        cmp     cl, 64
        jae     all_out
        cmp     cl, 32
        jae     past_low
        shld    edx, eax, cl
        shl     eax, cl
        ret

past_low:
        mov     edx, eax
        xor     eax, eax
        and     cl, 31
        shl     edx, cl
        ret

all_out:
        xor     eax, eax
        xor     edx, edx
        ret
_allshl endp

        end
