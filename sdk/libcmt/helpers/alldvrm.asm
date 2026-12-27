; signed 64-bit division and remainder. pop both operands and return the
; truncated quotient in edx:eax and remainder in ebx:ecx. the remainder takes
; the dividend's sign. dividing -2^63 by -1 returns -2^63. zero divisors raise a
; divide error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once edi, esi and ebp are pushed
dividend_low    textequ <dword ptr [esp + 16]>
dividend_high   textequ <dword ptr [esp + 20]>
divisor_low     textequ <dword ptr [esp + 24]>
divisor_high    textequ <dword ptr [esp + 28]>

; @asm opcode: rcr
_alldvrm proc
        push    edi
        push    esi
        push    ebp

; negate each negative operand in place. edi counts them, and the quotient
; is negative where it is 1. ebp is 1 where the dividend, and so the remainder,
; is negative
        xor     edi, edi
        xor     ebp, ebp
        mov     eax, dividend_high
        or      eax, eax
        jge     dividend_magnitude
        inc     edi
        inc     ebp
        mov     edx, dividend_low
        neg     eax
        neg     edx
        sbb     eax, 0
        mov     dividend_high, eax
        mov     dividend_low, edx
dividend_magnitude:
        mov     eax, divisor_high
        or      eax, eax
        jge     divisor_magnitude
        inc     edi
        mov     edx, divisor_low
        neg     eax
        neg     edx
        sbb     eax, 0
        mov     divisor_high, eax
        mov     divisor_low, edx
divisor_magnitude:
        or      eax, eax
        jnz     long_divisor

; a divisor of 32 bits: long division, a half of the dividend at a time. the
; quotient, in ebx:esi, times the divisor then gives the remainder
        mov     ecx, divisor_low
        mov     eax, dividend_high
        xor     edx, edx
        div     ecx
        mov     ebx, eax
        mov     eax, dividend_low
        div     ecx
        mov     esi, eax
        mov     eax, ebx
        mul     divisor_low
        mov     ecx, eax
        mov     eax, esi
        mul     divisor_low
        add     edx, ecx
        jmp     remainder

; a longer divisor: shift both operands right until it fits in 32 bits. the
; quotient is then exact, or one too high where its product with the divisor
; passes the dividend. the product then loses one divisor
long_divisor:
        mov     ebx, eax
        mov     ecx, divisor_low
        mov     edx, dividend_high
        mov     eax, dividend_low
shift:
        shr     ebx, 1
        rcr     ecx, 1
        shr     edx, 1
        rcr     eax, 1
        or      ebx, ebx
        jnz     shift
        div     ecx
        mov     esi, eax
        mul     divisor_high
        mov     ecx, eax
        mov     eax, divisor_low
        mul     esi
        add     edx, ecx
        jc      too_large
        cmp     edx, dividend_high
        ja      too_large
        jb      quotient_found
        cmp     eax, dividend_low
        jbe     quotient_found
too_large:
        dec     esi
        sub     eax, divisor_low
        sbb     edx, divisor_high
quotient_found:
        xor     ebx, ebx

; the product less the dividend is the remainder negated, which is right for a
; negative dividend
remainder:
        sub     eax, dividend_low
        sbb     edx, dividend_high
        dec     ebp
        jns     remainder_signed
        neg     edx
        neg     eax
        sbb     edx, 0

remainder_signed:
        mov     ecx, edx
        mov     edx, ebx
        mov     ebx, ecx
        mov     ecx, eax
        mov     eax, esi
        dec     edi
        jnz     done
        neg     edx
        neg     eax
        sbb     edx, 0
done:
        pop     ebp
        pop     esi
        pop     edi
        ret     16
_alldvrm endp

        end
