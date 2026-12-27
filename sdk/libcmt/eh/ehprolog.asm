; size-optimized C++ functions call this prologue to set up exception
; handling. EHRegistrationNode from ehdata.h starts at ebp - 12
;
;       ebp + 4         the function's return address
;       ebp             its caller's ebp
;       ebp - 4         state
;       ebp - 8         frameHandler
;       ebp - 12        pNext

        .386
        .model  flat, C

; the head of the list. exsup.asm defines the symbol as 0
        extrn   syscall __except_list:abs

        .code
        assume  fs:nothing

; as in ehdata.h
EH_EMPTY_STATE                  equ     -1

; it takes the function's handler in eax. the registration it links starts with
; EH_EMPTY_STATE as its state
; @asm abi: it returns with ebp set, and with the registration left on the stack
_EH_prolog proc
        push    EH_EMPTY_STATE
        push    eax
        mov     eax, dword ptr fs:__except_list
        push    eax

; the caller's ebp takes the place of this routine's return address, which moves
; below the registration
        mov     eax, dword ptr [esp + 12]
        mov     dword ptr fs:__except_list, esp
        mov     dword ptr [esp + 12], ebp
        lea     ebp, [esp + 12]
        push    eax
        ret
_EH_prolog endp

        end
