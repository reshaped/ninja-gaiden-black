; _except_handler3 handles functions with __try. _seh_longjmp_unwind unwinds a
; frame during longjmp

        .386
        .model  flat, C
        option  prologue:none, epilogue:none

        include seh.inc

        extrn   _global_unwind2:near
        extrn   _local_unwind2:near
        extrn   _NLG_Notify:near

        .code

; eight bytes just before the handler, which nothing reads
        public  except_handler3_signature
except_handler3_signature label byte
        db      'VC20'
        db      'XC00'

; the handler's arguments, and the EXCEPTION_POINTERS it builds
exception_record        textequ <dword ptr [ebp + 8]>
registration            textequ <dword ptr [ebp + 12]>
context_record          textequ <dword ptr [ebp + 16]>
pointers                textequ <[ebp - 8]>
pointers_record         textequ <dword ptr [ebp - 8]>
pointers_context        textequ <dword ptr [ebp - 4]>

; it takes the arguments of excpt.h's _except_handler, and returns an
; EXCEPTION_DISPOSITION. the filters and blocks it calls run with the function's
; ebp
;
; for an exception, it calls the function's filters from the try level out. a
; filter's 0 passes the exception on to the next level out. a negative result
; resumes the program where the exception was raised. a positive one runs the
; __except block, which never returns here. past the outermost level, the search
; goes on to the next registration
;
; for an unwind, it runs the __finally blocks from the try level out
; @asm opcode: cld
_except_handler3 proc
        push    ebp
        mov     ebp, esp
        sub     esp, 8
        push    ebx
        push    esi
        push    edi
        push    ebp
        cld
        mov     ebx, registration
        mov     eax, exception_record
        test    dword ptr [eax + EXCEPTION_RECORD_FLAGS], UNWIND_FLAGS
        jnz     unwinding
        mov     pointers_record, eax
        mov     eax, context_record
        mov     pointers_context, eax
        lea     eax, pointers
        mov     dword ptr [ebx + REGISTRATION_POINTERS], eax
        mov     esi, dword ptr [ebx + REGISTRATION_TRY_LEVEL]
        mov     edi, dword ptr [ebx + REGISTRATION_SCOPE_TABLE]
next_level:
        cmp     esi, TRY_LEVEL_NONE
        je      continue_search
        lea     ecx, [esi + esi * 2]
        mov     eax, dword ptr [edi + ecx * 4 + SCOPE_FILTER]
        or      eax, eax
        jz      outer_level
        push    esi
        push    ebp
        lea     ebp, [ebx + REGISTRATION_EBP]
        xor     ebx, ebx
        xor     ecx, ecx
        xor     edx, edx
        xor     esi, esi
        xor     edi, edi
        call    eax
        pop     ebp
        pop     esi
        mov     ebx, registration
        or      eax, eax
        jz      outer_level
        js      continue_execution

; the filter accepts the exception. unwind newer registrations first, then the
; nested __try blocks inside the accepting filter's __try. run __except at the
; enclosing try level
        mov     edi, dword ptr [ebx + REGISTRATION_SCOPE_TABLE]
        push    ebx
        call    _global_unwind2
        add     esp, 4
        lea     ebp, [ebx + REGISTRATION_EBP]
        push    esi
        push    ebx
        call    _local_unwind2
        add     esp, 8
        lea     ecx, [esi + esi * 2]
        push    NOTIFY_EXCEPT
        mov     eax, dword ptr [edi + ecx * 4 + SCOPE_BLOCK]
        call    _NLG_Notify
        mov     eax, dword ptr [edi + ecx * 4 + SCOPE_ENCLOSING_LEVEL]
        mov     dword ptr [ebx + REGISTRATION_TRY_LEVEL], eax
        mov     eax, dword ptr [edi + ecx * 4 + SCOPE_BLOCK]
        xor     ebx, ebx
        xor     ecx, ecx
        xor     edx, edx
        xor     esi, esi
        xor     edi, edi
        call    eax

outer_level:
        mov     edi, dword ptr [ebx + REGISTRATION_SCOPE_TABLE]
        lea     ecx, [esi + esi * 2]
        mov     esi, dword ptr [edi + ecx * 4 + SCOPE_ENCLOSING_LEVEL]
        jmp     next_level

continue_execution:
        mov     eax, ExceptionContinueExecution
        jmp     done

continue_search:
        mov     eax, ExceptionContinueSearch
        jmp     done

unwinding:
        push    ebp
        lea     ebp, [ebx + REGISTRATION_EBP]
        push    TRY_LEVEL_NONE
        push    ebx
        call    _local_unwind2
        add     esp, 8
        pop     ebp
        mov     eax, ExceptionContinueSearch

done:
        pop     ebp
        pop     edi
        pop     esi
        pop     ebx
        mov     esp, ebp
        pop     ebp
        ret
_except_handler3 endp

; a _JUMP_BUFFER's Ebp, Registration and TryLevel, as setjmp.h lays it out
JUMP_BUFFER_EBP                 equ     0
JUMP_BUFFER_REGISTRATION        equ     24
JUMP_BUFFER_TRY_LEVEL           equ     28

; run the __finally blocks exited by a longjmp. start at the current try level
; of the saved registration and unwind to the try level in jump_buffer. this
; build never calls the helper
; @asm abi: it runs the blocks with the ebp that the buffer saved
_seh_longjmp_unwind proc stdcall, jump_buffer:dword
        push    ebp

; the parameter is named only to end the public name in @4. ebp isn't this
; procedure's, so the code reads it through esp
        mov     ecx, dword ptr [esp + 8]
        mov     ebp, dword ptr [ecx + JUMP_BUFFER_EBP]
        mov     eax, dword ptr [ecx + JUMP_BUFFER_TRY_LEVEL]
        push    eax
        mov     eax, dword ptr [ecx + JUMP_BUFFER_REGISTRATION]
        push    eax
        call    _local_unwind2
        add     esp, 8
        pop     ebp
        ret     4
_seh_longjmp_unwind endp

        end
