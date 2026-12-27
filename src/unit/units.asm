; define the array here so player_part_11_point can alias
; units[0].points[11] in effect/draw/kind_8b.cpp

        .386
        .model  flat

; kind_8b.cpp checks these values against sizeof units and
; offsetof(Unit, points[11])
UNITS_SIZE              equ     0a0000h
PLAYER_PART_11_POINT    equ     0a00h

        public  ?units@@3PAUUnit@@A
        public  ?player_part_11_point@@3UVector@@A

; align units to 16 bytes for its Vector fields
_BSS    segment para public 'BSS'
?units@@3PAUUnit@@A                     label   byte
        db      PLAYER_PART_11_POINT dup (?)
?player_part_11_point@@3UVector@@A      label   byte
        db      UNITS_SIZE - PLAYER_PART_11_POINT dup (?)
_BSS    ends

        end
