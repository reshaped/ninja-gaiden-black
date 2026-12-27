; unsigned 64-bit division and remainder. pop both operands and return the
; quotient in edx:eax and remainder in ebx:ecx. zero divisors raise a divide
; error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once esi is pushed
dividend_low    textequ <dword ptr [esp + 8]>
dividend_high   textequ <dword ptr [esp + 12]>
divisor_low     textequ <dword ptr [esp + 16]>
divisor_high    textequ <dword ptr [esp + 20]>

; @asm opcode: rcr
_aulldvrm proc
        push    esi
        mov     eax, divisor_high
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

; the product less the dividend is the remainder negated
remainder:
        sub     eax, dividend_low
        sbb     edx, dividend_high
        neg     edx
        neg     eax
        sbb     edx, 0
        mov     ecx, edx
        mov     edx, ebx
        mov     ebx, ecx
        mov     ecx, eax
        mov     eax, esi
        pop     esi
        ret     16
_aulldvrm endp

        end
