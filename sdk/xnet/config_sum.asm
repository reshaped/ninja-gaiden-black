; sum bytes / 4 dwords from the configuration sector at data. count the carries
; and add them back at the end

        .386
        option  language:c, casemap:none
        option  prologue:none, epilogue:none

; the code goes into XNET, as section.h puts the library's C++ code. the flat
; model is left out, since its empty _TEXT would have the linker pad with
; zeros
XNET    segment dword public use32 'CODE'
        assume  cs:XNET, ds:XNET, es:nothing, ss:nothing

; @asm operand: ecx holds data, edx the byte count and ebx the carries. the game
; places this routine among the functions from config.cpp. saving ebp and ebx is
; consistent with inline assembly using ebx
xnet_config_sum proc stdcall, data:dword, bytes:dword
        push    ebp
        mov     ebp, esp
        push    ebx
        mov     ecx, data
        mov     edx, bytes
        xor     eax, eax
        xor     ebx, ebx
        shr     edx, 2
        test    edx, edx
        je      done
next:
        add     eax, [ecx]
        adc     ebx, 0
        add     ecx, 4
        dec     edx
        jne     next
done:
        add     eax, ebx
        adc     eax, 0
        pop     ebx
        pop     ebp
        ret     8
xnet_config_sum endp

XNET    ends

        end
