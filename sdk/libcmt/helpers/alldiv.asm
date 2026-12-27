; signed 64-bit division. pop both operands and return the quotient in edx:eax,
; truncated toward zero. dividing -2^63 by -1 returns -2^63. zero divisors raise
; a divide error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once edi, esi and ebx are pushed
dividend_low    textequ <dword ptr [esp + 16]>
dividend_high   textequ <dword ptr [esp + 20]>
divisor_low     textequ <dword ptr [esp + 24]>
divisor_high    textequ <dword ptr [esp + 28]>

; @asm opcode: rcr
_alldiv proc
        push    edi
        push    esi
        push    ebx

; negate each negative operand in place. edi counts them, and the quotient
; is negative where it is 1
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

; a divisor of 32 bits: long division, a half of the dividend at a time
        mov     ecx, divisor_low
        mov     eax, dividend_high
        xor     edx, edx
        div     ecx
        mov     ebx, eax
        mov     eax, dividend_low
        div     ecx
        mov     edx, ebx
        jmp     sign

; a longer divisor: shift both operands right until it fits in 32 bits. the
; quotient is then exact, or one too high where its product with the divisor
; passes the dividend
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
quotient_found:
        xor     edx, edx
        mov     eax, esi

sign:
        dec     edi
        jnz     done
        neg     edx
        neg     eax
        sbb     edx, 0
done:
        pop     ebx
        pop     esi
        pop     edi
        ret     16
_alldiv endp

        end
