; hori_dial_help's LANGUAGES texts, 8 bytes nothing reads and the dial's six
; points. stage/set/hori.cpp reads the points through hori_dial_points, a
; second name 16 bytes in, which no compiled object can place

        .386
        .model  flat
        option  casemap:none

        include stage/set/hori_dial/values.inc

; hori.cpp checks the help size, first point offset and total size against
; its declarations. both offsets are relative to hori_dial_help
HELP_SIZE               equ     18h
POINTS_OFFSET           equ     10h
FIRST_POINT_OFFSET      equ     20h
STORAGE_SIZE            equ     80h

; hori.cpp's two names, as its compiler decorates them
hori_dial_help          textequ <?hori_dial_help@@3PAPADA>
hori_dial_points        textequ <?hori_dial_points@@3PAY03MA>

        public  hori_dial_help, hori_dial_points

        .const
        include stage/set/hori_dial/text.inc

        .data
hori_dial_help          label   dword
        dd      HORI_DIAL_HELP_0_TEXT, HORI_DIAL_HELP_1_TEXT
        dd      HORI_DIAL_HELP_2_TEXT, HORI_DIAL_HELP_3_TEXT
hori_dial_points        label   dword
        .errnz  hori_dial_points - hori_dial_help - POINTS_OFFSET
        dd      HORI_DIAL_HELP_4_TEXT, HORI_DIAL_HELP_5_TEXT
        .errnz  $ - hori_dial_help - HELP_SIZE
        db      FIRST_POINT_OFFSET - HELP_SIZE dup (0)
        HORI_DIAL_POINTS
        .errnz  $ - hori_dial_help - STORAGE_SIZE

        end
