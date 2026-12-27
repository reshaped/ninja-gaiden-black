; htons swaps both bytes of a 16-bit value. the linker groups it with socket.cpp

        .386
        option  language:c, casemap:none
        option  prologue:none, epilogue:none

; the code goes into XNET, where section.h puts the library's C++ code. there is
; no .model, since the empty _TEXT of flat would have the linker pad with zeros
XNET    segment dword public use32 'CODE'
        assume  cs:XNET, ds:XNET, es:nothing, ss:nothing

; @asm operand: the argument is loaded into ax, and its bytes are moved one at a
; time into ch and cl
htons proc stdcall, hostshort:word
        mov     ax, [esp + 4]
        mov     ch, al
        mov     cl, ah
        mov     ax, cx
        ret     4
htons endp

XNET    ends

        end
