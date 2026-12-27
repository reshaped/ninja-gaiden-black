; arithmetic right shift of edx:eax by cl. counts of 64 or more fill both dwords
; with copies of the sign bit. the compiler uses this helper for variable counts
; and some constant counts below 32

        .386
        .model  flat, C
        .code

; @asm operand: shrd by cl, where the compiler gives it only a constant count
_allshr proc
        cmp     cl, 64
        jae     all_out
        cmp     cl, 32
        jae     past_low
        shrd    eax, edx, cl
        sar     edx, cl
        ret

past_low:
        mov     eax, edx
        sar     edx, 31
        and     cl, 31
        sar     eax, cl
        ret

all_out:
        sar     edx, 31
        mov     eax, edx
        ret
_allshr endp

        end
