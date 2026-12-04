; =============================================================================
;  SNESCuri sound driver v1 (SPC700). Uploaded to audio RAM $0200 by the ROM.
;  Assemble with: tools/spc700asm.py runtime/spc_driver.s runtime/spc_driver.bin
;
;  Audio RAM map (written by the editor, see src/core/Music.h):
;    $0200  this driver          $0C00  sample directory (DIR = $0C)
;    $0D00  instruments: srcn, adsr1, adsr2, gain (4 bytes each)
;    $0E00  song: loop address (word), master volume, reserved
;    $0E04  event stream         then BRR samples
;
;  Event stream, processed once per 5 ms tick (timer 0, 8 kHz / 40):
;    $00          end: jump to loop address, or stop if it is 0
;    $01-$7F      wait n ticks
;    $80 lo hi    wait 16-bit ticks
;    $90+v p p l r i   note on voice v: pitch (lo,hi), volume L, R, instrument
;    $A0+v        note off voice v
;    $B0+v p p    set pitch      $C0+v l r   set volume
;  The C++ function snes::music::DriverWrites mirrors this code exactly.
; =============================================================================

DSPADDR = $f2
DSPDATA = $f3
CONTROL = $f1
T0DIV   = $fa
T0OUT   = $fd

DIRPAGE = $0C
INSTR   = $0D00
SONG    = $0E00
EVENTS  = $0E04

; direct-page variables
ptr     = $00
wait    = $02
kon     = $04
koff    = $05
koffchg = $06
vbase   = $07
voice   = $08
ticks   = $09
stopped = $0a
tmp     = $0b

.org $0200
Start:
        mov x,#$ef
        mov sp,x

        ; ---- DSP setup from the init table
        mov x,#$00
@init:
        mov a,!InitTable+x
        cmp a,#$ff
        beq @initdone
        mov DSPADDR,a
        inc x
        mov a,!InitTable+x
        mov DSPDATA,a
        inc x
        bra @init
@initdone:
        mov a,!SONG+2
        mov DSPADDR,#$0c
        mov DSPDATA,a           ; master volume L
        mov DSPADDR,#$1c
        mov DSPDATA,a           ; master volume R

        ; ---- state
        mov ptr,#<EVENTS
        mov ptr+1,#>EVENTS
        mov wait,#$00
        mov wait+1,#$00
        mov koff,#$00
        mov stopped,#$00

        ; ---- 200 Hz tick timer
        mov T0DIV,#40
        mov CONTROL,#$01

Main:
        mov a,T0OUT
        beq Main
        mov ticks,a
@tick:
        call Tick
        dbnz ticks,@tick
        bra Main

; -----------------------------------------------------------------------------
Tick:
        mov a,stopped
        bne @ret
        movw ya,wait
        beq @read
        decw wait
@ret:
        ret
@read:
        mov kon,#$00
        mov koffchg,#$00
Op:
        call Fetch
        cmp a,#$00
        beq OpEnd
        cmp a,#$80
        bcc OpWait8
        beq OpWait16
        mov tmp,a
        and a,#$07
        mov voice,a
        xcn a
        mov vbase,a
        mov a,tmp
        and a,#$f0
        cmp a,#$90
        beq OpNoteOn
        cmp a,#$a0
        beq OpNoteOff
        cmp a,#$b0
        beq OpPitch
        cmp a,#$c0
        beq OpVolume
        jmp StopSong

OpWait8:
        dec a
        mov wait,a
        mov wait+1,#$00
        jmp Flush

OpWait16:
        call Fetch
        mov wait,a
        call Fetch
        mov wait+1,a
        decw wait
        jmp Flush

OpEnd:
        mov a,!SONG+1
        mov tmp,a
        mov a,!SONG
        or a,tmp
        bne @loop
        jmp StopSong
@loop:
        mov a,!SONG
        mov ptr,a
        mov a,!SONG+1
        mov ptr+1,a
        jmp Op

OpNoteOff:
        mov x,voice
        mov a,!Bits+x
        or a,koff
        mov koff,a
        mov koffchg,#$01
        jmp Op

OpPitch:
        call Fetch
        mov y,#$02
        call SetReg
        call Fetch
        mov y,#$03
        call SetReg
        jmp Op

OpVolume:
        call Fetch
        mov y,#$00
        call SetReg
        call Fetch
        mov y,#$01
        call SetReg
        jmp Op

OpNoteOn:
        call Fetch
        mov y,#$02
        call SetReg             ; pitch low
        call Fetch
        mov y,#$03
        call SetReg             ; pitch high
        call Fetch
        mov y,#$00
        call SetReg             ; volume left
        call Fetch
        mov y,#$01
        call SetReg             ; volume right
        call Fetch              ; instrument number
        asl a
        asl a
        mov x,a
        mov a,!INSTR+x
        mov y,#$04
        call SetReg             ; sample number
        mov a,!INSTR+1+x
        mov y,#$05
        call SetReg             ; ADSR1
        mov a,!INSTR+2+x
        mov y,#$06
        call SetReg             ; ADSR2
        mov a,!INSTR+3+x
        mov y,#$07
        call SetReg             ; GAIN
        mov x,voice
        mov a,!Bits+x
        or a,kon
        mov kon,a
        mov a,!Bits+x
        eor a,#$ff
        and a,koff
        mov koff,a
        mov koffchg,#$01
        jmp Op

StopSong:
        mov stopped,#$01
        mov koff,#$ff
        mov koffchg,#$01
        mov kon,#$00

Flush:
        mov a,koffchg
        beq @kon
        mov DSPADDR,#$5c
        mov DSPDATA,koff
@kon:
        mov a,kon
        beq @done
        mov DSPADDR,#$4c
        mov DSPDATA,a
@done:
        ret

; -----------------------------------------------------------------------------
; Fetch: A = next event byte
Fetch:
        mov y,#$00
        mov a,[ptr]+y
        incw ptr
        ret

; SetReg: write A to DSP register (vbase | Y). Preserves X.
SetReg:
        push a
        mov a,y
        or a,vbase
        mov DSPADDR,a
        pop a
        mov DSPDATA,a
        ret

; -----------------------------------------------------------------------------
Bits:
        .byte $01, $02, $04, $08, $10, $20, $40, $80

InitTable:
        .byte $6c, $20          ; FLG: unmute, echo writes off
        .byte $4c, $00          ; KON
        .byte $5c, $00          ; KOFF
        .byte $2c, $00          ; EVOL L
        .byte $3c, $00          ; EVOL R
        .byte $0d, $00          ; EFB
        .byte $2d, $00          ; PMON
        .byte $3d, $00          ; NON
        .byte $4d, $00          ; EON
        .byte $5d, DIRPAGE      ; DIR
        .byte $6d, $ff          ; ESA
        .byte $7d, $00          ; EDL
        .byte $ff
