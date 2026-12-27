; fs:[4] points to the top of the thread stack

        .386
        .model  flat, C
; @asm abi: an absolute symbol, which no compiled object defines
        public  _tls_array
_tls_array      equ     4
        end
