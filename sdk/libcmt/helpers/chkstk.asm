; _chkstk and _alloca_probe share a stack probe for large frames and dynamic
; allocations. both lower esp by eax bytes, touching pages from the top down to
; avoid skipping the guard page. only eax, esp and flags change

        .386
        .model  flat, C
        .code

PAGE_SIZE       equ     1000h

; @asm abi: it holds no code, and runs on into _alloca_probe, which writes esp
_chkstk proc
_chkstk endp

; @asm abi: it writes esp, and returns to its caller on the moved stack
_alloca_probe proc
        test    eax, eax
        jz      done
        cmp     eax, PAGE_SIZE
        jae     probe_pages

; less than a page, counted from the caller's esp, just above the return address
        neg     eax
        add     eax, esp
        add     eax, 4
        test    dword ptr [eax], eax
        xchg    eax, esp
        mov     eax, dword ptr [eax]
        push    eax
done:
        ret

; a page or more. with ecx pushed, the caller's esp is 8 bytes above this one
probe_pages:
        push    ecx
        lea     ecx, [esp + 8]
next_page:
        sub     ecx, PAGE_SIZE
        sub     eax, PAGE_SIZE
        test    dword ptr [ecx], eax
        cmp     eax, PAGE_SIZE
        jae     next_page
        sub     ecx, eax
        mov     eax, esp
        test    dword ptr [ecx], eax
        mov     esp, ecx
        mov     ecx, dword ptr [eax]
        mov     eax, dword ptr [eax + 4]
        push    eax
        ret
_alloca_probe endp

        end
