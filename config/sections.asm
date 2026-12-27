; Establish section order before the first SDK object. Put the data
; sections ahead of .tls, which the Xbox image builder removes.

        .386
        .model flat
        option dotname, casemap:none
D3DX segment byte public 'CODE'
D3DX ends
DSOUND segment byte public 'CODE'
DSOUND ends
XONLINE segment byte public 'CODE'
XONLINE ends
XNET segment byte public 'CODE'
XNET ends
PSFD00 segment byte public 'CODE'
PSFD00 ends
XGRPH segment byte public 'CODE'
XGRPH ends
D3D segment byte public 'CODE'
D3D ends
XPP segment byte public 'CODE'
XPP ends
DOLBY segment byte public 'DATA'
DOLBY ends
XON_RD segment byte public readonly 'CONST'
XON_RD ends

; End-of-code alignment before handlers and merged data.
.text$w segment byte public 'CODE'
    db 8 dup(0cch)
.text$w ends
.text$z segment byte public 'CODE'
    db 3 dup(0)
.text$z ends
XNET$z segment byte public 'CODE'
    db 4 dup(0cch)
XNET$z ends
XGRPH$z segment byte public 'CODE'
    db 7 dup(0cch)
XGRPH$z ends
D3D$z segment byte public 'CODE'
    db 4 dup(0cch)
D3D$z ends
DSOUND$z segment byte public 'CODE'
    db 6 dup(0cch)
DSOUND$z ends

; The final word of each section is complete in the image.
PSFD00$z segment byte public 'CODE'
    db 0
PSFD00$z ends
XONLINE$z segment byte public 'CODE'
    db 0
XONLINE$z ends
XGRPH_RW$z segment byte public 'DATA'
    db 2 dup(0)
XGRPH_RW$z ends

; Direct3D's copies of SCREEN_OFFSET_BIAS and FOG_EMPTY_RANGE_SCALE.
; Native definitions keep LTCG's shared constants in Direct3D's data.
D3D_A$003d49ac segment byte public 'DATA'
    public __real@3f080000
__real@3f080000 real4 0.53125
D3D_A$003d49ac ends
D3D_A$003d4ad0 segment byte public 'DATA'
    public __real@46000000
__real@46000000 real4 8192.0
D3D_A$003d4ad0 ends

; Space between Direct3D globals.
D3D_ZI$003d5f14 segment byte public 'BSS'
    db 12 dup(?)
D3D_ZI$003d5f14 ends
D3D_ZI$003d9280 segment byte public 'BSS'
    db 4 dup(?)
D3D_ZI$003d9280 ends
D3D_ZI$003d9584 segment byte public 'BSS'
    db 4 dup(?)
D3D_ZI$003d9584 ends

; Allocate two C common symbols in the USB driver tables.
.wbss$0045b744 segment byte public 'BSS'
    public _mu_mounted_drives
_mu_mounted_drives dd ?
.wbss$0045b744 ends
.wbss$0045e9c0 segment byte public 'BSS'
    public _ohcd_interrupt_count
_ohcd_interrupt_count dd ?
    db 8 dup(?)
.wbss$0045e9c0 ends

; Alignment between CRT objects, including the two private rounding modes.
gap macro part, count
part segment byte public 'DATA'
    db count dup(0)
part ends
endm

        gap .ad$00418368z, 4
        gap .ad$0041bad4z, 8
        gap .ad$0041bae0z, 12
        gap .ad$0041bb14z, 3
        gap .ad$0041bb1cz, 8
        gap .ad$0041bc40z, 2
        gap .ad$0041bc58z, 4
        gap .ad$0041bdc8z, 4
        gap .ad$0041c1d4z, 2
        gap .ad$0041c24az, 2
        gap .ad$0041c470z, 8
        gap .ad$0041c568z, 4
        gap .data$0045b724z, 23

; tools/segments.py reserves space between globals and reads data from
; the disc for ranges no source claims
        include storage.inc
        end
