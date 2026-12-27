; unsigned 64-bit division. pop both operands and return the quotient in
; edx:eax. zero divisors raise a divide error

        .386
        .model  flat, C
        .code

; the arguments, where they lie once ebx and esi are pushed
dividend_low    textequ <dword ptr [esp + 12]>
dividend_high   textequ <dword ptr [esp + 16]>
divisor_low     textequ <dword ptr [esp + 20]>
divisor_high    textequ <dword ptr [esp + 24]>

; @asm opcode: rcr
_aulldiv proc
        push    ebx
        push    esi
        mov     eax, divisor_high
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
        jmp     done

; a longer divisor: shift both operands right until it fits in 32 bits. the
; quotient is then exact, or one too high where its product with the divisor
; passes the dividend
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
quotient_found:
        xor     edx, edx
        mov     eax, esi

done:
        pop     esi
        pop     ebx
        ret     16
_aulldiv endp

        end
