; shared zero-byte test for strchr, strncat and strncpy

; compare each dword with its sum with ZERO_TEST_ADD. any equal bit selected by
; ZERO_TEST_BITS signals a possible zero byte. a false positive requires a high
; byte of 80h and agreement on ZERO_TEST_TOP_BIT alone
ZERO_TEST_ADD                   equ     7efefeffh
ZERO_TEST_TOP_BIT               equ     80000000h
ZERO_TEST_LOW_BITS              equ     01010100h
ZERO_TEST_BITS                  equ     ZERO_TEST_TOP_BIT or ZERO_TEST_LOW_BITS
