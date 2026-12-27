; what the C runtime's x87 math functions in assembly share: the control word,
; the parts of a double, the errors, the operations, and the frame and tables
; of the dispatchers
;
; _cintrindisp1, _cintrindisp2, _ctrandisp1 and _ctrandisp2 make the
; frame. everything under them addresses it through ebp: the dispatch on the
; class of the arguments, each function's own code, the routines that return
; its special values, and the way out through the error handling

; the control word acos, asin and pow run under where their caller's precision
; is 53 bits: rounding to nearest, every exception masked. a caller's word
; equal to it needs no load and no restore
CW_DEFAULT              equ     027fh

; the parts of a control word, as trans.h names them: the masks of the six
; exceptions and the inexact result's own, the precision with its values for
; 53 and 64 bits, and the infinity control
IMCW_EM                 equ     003fh
IEM_INEXACT             equ     0020h
IMCW_PC                 equ     0300h
IPC_53                  equ     0200h
IPC_64                  equ     0300h
IIC_AFFINE              equ     1000h

; the bits of a double's high dword. the exponent's are all set in an infinity
; or a NaN, and none in a zero or a denormal. HIGH_EXPONENT_ONE is the exponent
; of 1. the mantissa's top bit is set in a quiet NaN
HIGH_SIGN               equ     80000000h
HIGH_EXPONENT           equ     7ff00000h
HIGH_EXPONENT_ONE       equ     3ff00000h
HIGH_MANTISSA           equ     000fffffh
HIGH_QUIET              equ     00080000h

; EXTENDED_EXPONENT is an 80-bit number's exponent with every bit set, as the
; top half of the dword at its offset 6. EXTENDED_SHIFT is how far a double's
; mantissa lies below an 80-bit number's
EXTENDED_EXPONENT       equ     7fff0000h
EXTENDED_SHIFT          equ     11

TRANS_FRAME_SIZE        equ     720

; the result as a double, and its sign and exponent word, for the test of its
; range
trans_result            textequ <qword ptr [ebp - 720]>
trans_result_top        textequ <word ptr [ebp - 714]>

; bit 0 marks arguments passed on the x87 stack. bit 1 marks a two-argument
; function and is never read
trans_flags             textequ <byte ptr [ebp - 712]>
TRANS_ON_X87            equ     1
TRANS_TWO               equ     2

; the caller's control word, the one the function runs with, and the status
; word of a test, with its high byte, where the condition codes are
trans_saved_cw          textequ <word ptr [ebp - 164]>
trans_cw                textequ <word ptr [ebp - 162]>
trans_status            textequ <word ptr [ebp - 160]>
trans_status_high       textequ <byte ptr [ebp - 159]>

; the condition codes C0 and C3 in a status word's high byte. a comparison or
; ftst sets C0 for below and C3 for equal
STATUS_C0               equ     01h
STATUS_C3               equ     40h
; the inexact result's flag in a status word, as trans.h names it
ISW_INEXACT             equ     0020h

; a NaN, stored to read the top byte of its fraction: bit 6 is set in a quiet
; one
trans_nan               textequ <tbyte ptr [ebp - 158]>
trans_nan_top           textequ <byte ptr [ebp - 151]>
QUIET                   equ     40h

; the function's table, and the error found on the way: none, one of the
; errors below, or an order to test the result's range on the way out
trans_table             textequ <dword ptr [ebp - 148]>
trans_error             textequ <byte ptr [ebp - 144]>
CHECK_OVERFLOW          equ     -1
CHECK_RANGE             equ     -2

; set by _ctrandisp2 alone, and read by nothing
trans_unk_8f            textequ <byte ptr [ebp - 143]>

; what _87except is given: the error, the function's name, its arguments and
; its result
trans_exception         textequ <[ebp - 142]>
trans_exception_type    textequ <dword ptr [ebp - 142]>
trans_exception_name    textequ <dword ptr [ebp - 138]>
trans_exception_arg1    textequ <qword ptr [ebp - 134]>
trans_exception_arg2    textequ <qword ptr [ebp - 126]>
trans_exception_result  textequ <qword ptr [ebp - 118]>

; a function's table, which the dispatchers are given in edx: the length of its
; name and the name, the count of its arguments, the operation's number, and
; from TABLE_ROUTINES the routine for each class of argument
TABLE_NAME              equ     1
TABLE_ARGUMENTS         equ     13
TABLE_OPERATION         equ     14
TABLE_ROUTINES          equ     16

; the offsets among a table's routines, for a function of one argument: an
; ordinary number, a zero or a denormal, a NaN, an infinity
ROUTINE_NORMAL          equ     0
ROUTINE_ZERO            equ     4
ROUTINE_NAN             equ     8
ROUTINE_INFINITY        equ     12

; the errors, as _87except takes them: math.h's _DOMAIN to _UNDERFLOW, a quiet
; NaN, and an inexact result
ERROR_DOMAIN            equ     1
ERROR_SING              equ     2
ERROR_OVERFLOW          equ     3
ERROR_UNDERFLOW         equ     4
ERROR_QUIET_NAN         equ     7
ERROR_INEXACT           equ     8

; shared _FP_OPERATION_CODE values from fpieee.h. the dispatcher uses the
; caller's rounding mode for sqrt and passes both arguments to pow's error
; handler
OP_SQRT                 equ     5
OP_POW                  equ     29

; _d_inttype, _isintTOS and pow_integer_kind classify the exponent as a
; noninteger, an odd integer or an even integer
_D_NOINT        equ     0
_D_ODD          equ     1
_D_EVEN         equ     2

; stack space around _powhlp in pow.asm and exp.asm. the double result sits
; below the saved x87 state
RESULT_SIZE             equ     8
FSAVE_SIZE              equ     108
