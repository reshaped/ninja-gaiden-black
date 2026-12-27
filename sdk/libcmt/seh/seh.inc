; what the sources of structured exception handling share. a function with
; __try links a registration at the head of the list at fs:[0]. the
; registration points to a scope table, with an entry for each __try

; the head of the list is the dword at fs:[0]. compiled code addresses it as
; fs:__except_list. exsup.asm defines the symbol as 0. syscall keeps the name
; as written, where C would add an underscore
        externdef syscall __except_list:abs

; a registration's first dword points to the registration linked before
; it. its second is its handler. a function with __try adds its scope table
; and try level. its registration stands 16 bytes below its ebp
REGISTRATION_HANDLER            equ     4
REGISTRATION_SCOPE_TABLE        equ     8
REGISTRATION_TRY_LEVEL          equ     12
REGISTRATION_EBP                equ     16

; the dword just below a function's registration. the handler stores the
; address of the exception's EXCEPTION_POINTERS there. the function's filters
; read it
REGISTRATION_POINTERS           equ     -4

; a try level is the index in the scope table of the innermost __try the
; function is in. at TRY_LEVEL_NONE the function is in no __try
TRY_LEVEL_NONE                  equ     -1

; an entry of a scope table is 12 bytes, for one __try. its dwords are the try
; level around the __try, the filter and the __except or __finally block. an
; entry for a __finally has a filter of 0
SCOPE_ENCLOSING_LEVEL           equ     0
SCOPE_FILTER                    equ     4
SCOPE_BLOCK                     equ     8

; the offset of an EXCEPTION_RECORD's ExceptionFlags, and the two bits of
; winnt.h's EXCEPTION_UNWIND that the handlers test
EXCEPTION_RECORD_FLAGS          equ     4
EXCEPTION_UNWINDING             equ     2
EXCEPTION_EXIT_UNWIND           equ     4
UNWIND_FLAGS                    equ     EXCEPTION_UNWINDING or EXCEPTION_EXIT_UNWIND

; what a handler returns, as excpt.h's EXCEPTION_DISPOSITION numbers it
ExceptionContinueExecution      equ     0
ExceptionContinueSearch         equ     1
ExceptionCollidedUnwind         equ     3

; the codes that the callers of _NLG_Notify push: before an __except block,
; and before a __finally block
NOTIFY_EXCEPT                   equ     1
NOTIFY_FINALLY                  equ     101h
