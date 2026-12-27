; signed 64-bit remainder. pop both operands and return the remainder in edx:eax
; with the dividend's sign. zero divisors raise a divide error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once ebx and edi are pushed
dividend_low    textequ <dword ptr [esp + 12]>
dividend_high   textequ <dword ptr [esp + 16]>
divisor_low     textequ <dword ptr [esp + 20]>
divisor_high    textequ <dword ptr [esp + 24]>

; @asm opcode: rcr
_allrem proc
        push    ebx
        push    edi

; negate each negative operand in place. edi is 1 where the dividend, and so
; the remainder, is negative
        xor     edi, edi
        mov     eax, dividend_high
        or      eax, eax
        jge     dividend_magnitude
        inc     edi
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
        mov     edx, divisor_low
        neg     eax
        neg     edx
        sbb     eax, 0
        mov     divisor_high, eax
        mov     divisor_low, edx
divisor_magnitude:
        or      eax, eax
        jnz     long_divisor

; a divisor of 32 bits: long division, a half of the dividend at a time
        mov     ecx, divisor_low
        mov     eax, dividend_high
        xor     edx, edx
        div     ecx
        mov     eax, dividend_low
        div     ecx
        mov     eax, edx
        xor     edx, edx
        dec     edi
        jns     negate
        jmp     done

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
        mov     ecx, eax
        mul     divisor_high
        xchg    ecx, eax
        mul     divisor_low
        add     edx, ecx
        jc      too_large
        cmp     edx, dividend_high
        ja      too_large
        jb      remainder
        cmp     eax, dividend_low
        jbe     remainder
too_large:
        sub     eax, divisor_low
        sbb     edx, divisor_high

; the product less the dividend is the remainder negated, which is right for a
; negative dividend
remainder:
        sub     eax, dividend_low
        sbb     edx, dividend_high
        dec     edi
        jns     done

negate:
        neg     edx
        neg     eax
        sbb     edx, 0
done:
        pop     edi
        pop     ebx
        ret     16
_allrem endp

        end
