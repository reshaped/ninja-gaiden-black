; pop the x87 operand and return a signed 64-bit integer in edx:eax. fistp uses
; the current rounding mode. when that rounds away from zero, adjust by one
; toward zero. NaN and out-of-range values give 8000000000000000h

        .386
        .387
        .model  flat, C
        .code

; the sign bit of a float, and of a 64-bit integer's high half
SIGN_BIT        equ     80000000h

; the frame's slots, once esp is aligned to 16
difference      textequ <dword ptr [esp]>
rounded         textequ <qword ptr [esp + 16]>
rounded_low     textequ <dword ptr [esp + 16]>
rounded_high    textequ <dword ptr [esp + 20]>
value_float     textequ <dword ptr [esp + 24]>

; @asm abi: it takes its argument on the x87 stack
_ftol2 proc
        push    ebp
        mov     ebp, esp
        sub     esp, 32
        and     esp, -16

        fld     st(0)
        fst     value_float
        fistp   rounded
        fild    rounded
        mov     edx, value_float
        mov     eax, rounded_low
        test    eax, eax
        jz      low_zero

; difference is the value less the rounded value, as a float. the add of
; SIGN_BIT - 1 to its bits carries only where it is below 0, and not for a
; -0. for a negative value, difference's sign is flipped first, so that the add
; carries where difference was above 0
truncate:
        fsubp   st(1), st
        test    edx, edx
        jns     positive
        fstp    difference
        mov     ecx, difference
        xor     ecx, SIGN_BIT
        add     ecx, SIGN_BIT - 1
        adc     eax, 0
        mov     edx, rounded_high
        adc     edx, 0
        jmp     done
positive:
        fstp    difference
        mov     ecx, difference
        add     ecx, SIGN_BIT - 1
        sbb     eax, 0
        mov     edx, rounded_high
        sbb     edx, 0
        jmp     done

; keep 0 and 8000000000000000h unchanged. other values branch back to truncate
; with the high dword, including the sign bit, in edx
low_zero:
        mov     edx, rounded_high
        test    edx, not SIGN_BIT
        jnz     truncate
        fstp    value_float
        fstp    value_float
done:
        leave
        ret
_ftol2 endp

        end
