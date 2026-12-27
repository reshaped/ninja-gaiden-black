; stack unwinding runs __finally blocks. _abnormal_termination tells a block
; whether it ran during an unwind

        .386
        .model  flat, C

        include seh.inc

        extrn   RtlUnwind@16:near

; _local_unwind2 saves two dwords after its handler pointer. the first
; holds the last try level it wrote to the frame being unwound. the second
; points to that frame's registration
UNWIND_LEVEL                    equ     8
UNWIND_REGISTRATION             equ     12

; the parts of _NLG_Destination: ehdata.h's EH_MAGIC_NUMBER1, the address
; control goes to, a code and ebp
EH_MAGIC_NUMBER1                equ     19930520h
DESTINATION_ADDRESS             equ     4
DESTINATION_CODE                equ     8
DESTINATION_EBP                 equ     12

; the offset in fs of the list's head, public for the compiled code that names
; it
__except_list equ 0

        .data

; where control is about to go, for a debugger. nothing in the game reads it
        public  _NLG_Destination
_NLG_Destination dd EH_MAGIC_NUMBER1, 0, 0, 0

        .code
        assume  fs:nothing

target_registration     textequ <dword ptr [ebp + 8]>

; it unwinds every registration linked after target_registration
; @asm abi: it saves its own ebp across the call of RtlUnwind
_global_unwind2 proc
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    ebp
        push    0
        push    0
        push    offset unwound
        push    target_registration
        call    RtlUnwind@16
unwound:
        pop     ebp
        pop     edi
        pop     esi
        pop     ebx
        mov     esp, ebp
        pop     ebp
        ret
_global_unwind2 endp

exception_record        textequ <dword ptr [esp + 4]>
own_registration        textequ <dword ptr [esp + 8]>
dispatcher_context      textequ <dword ptr [esp + 16]>

; pass ordinary exceptions along. when an unwind reaches the registration for
; _local_unwind2, store the registration through dispatcher_context and return
; ExceptionCollidedUnwind
; @asm open: nothing in it is beyond compiled code
_unwind_handler proc
        mov     ecx, exception_record
        test    dword ptr [ecx + EXCEPTION_RECORD_FLAGS], UNWIND_FLAGS
        mov     eax, ExceptionContinueSearch
        jz      done
        mov     eax, own_registration
        mov     edx, dispatcher_context
        mov     dword ptr [edx], eax
        mov     eax, ExceptionCollidedUnwind
done:
        ret
_unwind_handler endp

unwound_registration    textequ <dword ptr [esp + 16]>

; the level in _local_unwind2's registration before it runs a block. it is no
; try level, so _abnormal_termination never matches it
UNWIND_LEVEL_UNSET              equ     -2

; run __finally blocks from the current try level out to stop_level,
; excluding stop_level itself. TRY_LEVEL_NONE unwinds them all. each block
; runs at the level enclosing its __try, with the caller's ebp pointing to
; the frame that linked unwound_registration
; @asm abi: it passes _NLG_Notify the block's address in eax
_local_unwind2 proc
        push    ebx
        push    esi
        push    edi
        mov     eax, unwound_registration
        push    eax
        push    UNWIND_LEVEL_UNSET
        push    offset _unwind_handler
        push    dword ptr fs:__except_list
        mov     dword ptr fs:__except_list, esp

; its arguments, now that its registration is linked
unwound_registration    textequ <dword ptr [esp + 32]>
stop_level              textequ <dword ptr [esp + 36]>
next_level:
        mov     eax, unwound_registration
        mov     ebx, dword ptr [eax + REGISTRATION_SCOPE_TABLE]
        mov     esi, dword ptr [eax + REGISTRATION_TRY_LEVEL]
        cmp     esi, TRY_LEVEL_NONE
        je      done
        cmp     esi, stop_level
        je      done
        lea     esi, [esi + esi * 2]
        mov     ecx, dword ptr [ebx + esi * 4 + SCOPE_ENCLOSING_LEVEL]
        mov     dword ptr [esp + UNWIND_LEVEL], ecx
        mov     dword ptr [eax + REGISTRATION_TRY_LEVEL], ecx
        cmp     dword ptr [ebx + esi * 4 + SCOPE_FILTER], 0
        jnz     not_finally
        push    NOTIFY_FINALLY
        mov     eax, dword ptr [ebx + esi * 4 + SCOPE_BLOCK]
        call    _NLG_Notify
        call    dword ptr [ebx + esi * 4 + SCOPE_BLOCK]
not_finally:
        jmp     next_level
done:
        pop     dword ptr fs:__except_list
        add     esp, 12
        pop     edi
        pop     esi
        pop     ebx
        ret
_local_unwind2 endp

; it returns 1 in a __finally block that _local_unwind2 runs, and else 0. a
; __finally block inside such a block gets 1 too, where both run at the same try
; level
; @asm abi: it reads the head of the list through fs, which compiled code reads
; only to link its own registration
_abnormal_termination proc
        xor     eax, eax
        mov     ecx, dword ptr fs:__except_list
        cmp     dword ptr [ecx + REGISTRATION_HANDLER], offset _unwind_handler
        jne     done
        mov     edx, dword ptr [ecx + UNWIND_REGISTRATION]
        mov     edx, dword ptr [edx + REGISTRATION_TRY_LEVEL]
        cmp     dword ptr [ecx + UNWIND_LEVEL], edx
        jne     done
        mov     eax, 1
done:
        ret
_abnormal_termination endp

; _NLG_Notify1 and _NLG_Notify record the address in eax, a code and ebp in
; _NLG_Destination. _NLG_Notify1 takes the code in ecx. each takes a pushed
; dword off the stack, and keeps every register
; @asm abi: it takes the address in eax
_NLG_Notify1 proc
        push    ebx
        push    ecx
        mov     ebx, offset _NLG_Destination
        jmp     fill_destination
_NLG_Notify1 endp

; @asm abi: it takes the address in eax
_NLG_Notify proc
        push    ebx
        push    ecx
        mov     ebx, offset _NLG_Destination
; @bug logic: the code recorded isn't the one pushed. ebp here is the frame of
; the function whose block is entered, so this reads the dword above that
; function's return address
        mov     ecx, dword ptr [ebp + 8]
fill_destination::
        mov     dword ptr [ebx + DESTINATION_CODE], ecx
        mov     dword ptr [ebx + DESTINATION_ADDRESS], eax
        mov     dword ptr [ebx + DESTINATION_EBP], ebp
        pop     ecx
        pop     ebx
        ret     4
_NLG_Notify endp

        end
