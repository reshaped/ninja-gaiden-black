; unsigned 64-bit remainder. pop both operands and return the remainder in
; edx:eax. zero divisors raise a divide error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once ebx is pushed
dividend_low    textequ <dword ptr [esp + 8]>
dividend_high   textequ <dword ptr [esp + 12]>
divisor_low     textequ <dword ptr [esp + 16]>
divisor_high    textequ <dword ptr [esp + 20]>

; @asm opcode: rcr
_aullrem proc
        push    ebx
        mov     eax, divisor_high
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
        jmp     done

; a longer divisor: shift both operands right until it fits in 32 bits. the
; quotient is then exact, or one too high where its product with the divisor
; passes the dividend. the product then loses one divisor
long_divisor:
        mov     ecx, eax
        mov     ebx, divisor_low
        mov     edx, dividend_high
        mov     eax, dividend_low
shift:
        shr     ecx, 1
        rcr     ebx, 1
        shr     edx, 1
        rcr     eax, 1
        or      ecx, ecx
        jnz     shift
        div     ebx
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

; the product less the dividend is the remainder negated
remainder:
        sub     eax, dividend_low
        sbb     edx, dividend_high
        neg     edx
        neg     eax
        sbb     edx, 0

done:
        pop     ebx
        ret     16
_aullrem endp

        end
