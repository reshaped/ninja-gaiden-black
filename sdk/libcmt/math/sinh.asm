; sinh, cosh and tanh take a double on the stack. _CIsinh, _CIcosh and _CItanh
; take it on the x87 stack. each passes the function table from fsinh.asm to its
; dispatcher in edx, outside the compiler's usual argument convention

        .386
        .model  flat, C

        extrn   _ctrandisp1:near
        extrn   _cintrindisp1:near

        extrn   sinh_table:byte
        extrn   cosh_table:byte
        extrn   tanh_table:byte

        .code

; @asm abi: it passes the table in edx, and runs on into to_ctrandisp1
sinh proc
        mov     edx, offset sinh_table
sinh endp

; @asm abi: it passes on the table in edx
to_ctrandisp1 proc
        jmp     _ctrandisp1
to_ctrandisp1 endp

; @asm abi: it passes the table in edx
cosh proc
        mov     edx, offset cosh_table
        jmp     to_ctrandisp1
cosh endp

; @asm abi: it passes the table in edx
tanh proc
        mov     edx, offset tanh_table
        jmp     to_ctrandisp1
tanh endp

; @asm abi: it takes its argument on the x87 stack, and runs on into
; to_cintrindisp1
_CIsinh proc
        mov     edx, offset sinh_table
_CIsinh endp

; @asm abi: it passes on the table in edx
to_cintrindisp1 proc
        jmp     _cintrindisp1
to_cintrindisp1 endp

; @asm abi: it takes its argument on the x87 stack
_CIcosh proc
        mov     edx, offset cosh_table
        jmp     to_cintrindisp1
_CIcosh endp

; @asm abi: it takes its argument on the x87 stack
_CItanh proc
        mov     edx, offset tanh_table
        jmp     to_cintrindisp1
_CItanh endp

        end
