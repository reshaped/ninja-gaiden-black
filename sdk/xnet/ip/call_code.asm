; xnet_call_code calls the logon server's challenge code as described in
; ip/sec.h. the game places it among ip.cpp's functions

        .386
        option  casemap:none

; the code goes into XNET, as section.h puts the library's C++ code. the flat
; model is left out, since its empty _TEXT would have the linker pad with
; zeros
XNET    segment dword public use32 'CODE'
        assume  cs:XNET, ds:XNET, es:nothing, ss:nothing

; MASM has no __fastcall. the procedure is named with no convention, and the
; name its callers use, @xnet_call_code@8, is a label at its entry
        option  language:syscall
        public  @xnet_call_code@8

; @asm opcode: pushfd and popfd
xnet_call_code proc
@xnet_call_code@8::
        push    ebp
        pushfd
        push    esi
        push    edi
        push    ebx
        mov     ebp, ecx
        lea     edi, [ebp - 100h]
        call    ebp
        pop     ebx
        pop     edi
        pop     esi
        popfd
        pop     ebp
        xor     eax, eax
        xor     ecx, ecx
        xor     edx, edx
        ret
xnet_call_code endp

XNET    ends

        end
