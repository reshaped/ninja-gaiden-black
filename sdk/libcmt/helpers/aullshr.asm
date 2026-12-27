; variable logical right shift of edx:eax by cl. counts of 64 or more return
; zero

        .386
        .model  flat, C
        .code

; @asm operand: shrd by cl, where the compiler gives it only a constant count
_aullshr proc
        cmp     cl, 64
        jae     all_out
        cmp     cl, 32
        jae     past_low
        shrd    eax, edx, cl
        shr     edx, cl
        ret

past_low:
        mov     eax, edx
        xor     edx, edx
        and     cl, 31
        shr     eax, cl
        ret

all_out:
        xor     eax, eax
        xor     edx, edx
        ret
_aullshr endp

        end
