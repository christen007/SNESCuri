; =============================================================================
;  SNESCuri runtime engine v1 - "Top-down" template
;  Bank 0 of a 128 KB LoROM. The editor fills banks 1-3 with game data and
;  patches the title + checksum. Assemble with: tools/asm65816.py
;
;  Game data header (written by the editor) at $02:F000:
;   +0  "SCDT"            +4  BG tile bytes      +6  BG map bytes
;   +8  BG1SC size bits   +9  OBSEL value        +10 map width px
;   +12 map height px     +14 sprite tile bytes  +16 frame size (16/32)
;   +18 frames per dir    +20 start X            +22 start Y
;   +24 speed (px/frame)  +26 anim delay         +28 has sprite
;   +32 frame tile table [dir*4 + frame] (16 bytes)
;   +48 OAM attribute per direction (4 bytes, $40 = h-flip)
;   +56 music: audio RAM image length (0 = no music); image at $04:8000
;       (continues at $05:8000), uploaded to $0200 and started there
;  Directions: 0 down, 1 left, 2 right, 3 up
; =============================================================================

; ---- PPU / CPU registers ----
INIDISP  = $2100
OBSEL    = $2101
OAMADDL  = $2102
OAMADDH  = $2103
BGMODE   = $2105
BG1SC    = $2107
BG12NBA  = $210B
BG1HOFS  = $210D
BG1VOFS  = $210E
VMAIN    = $2115
VMADDL   = $2116
CGADD    = $2121
TM       = $212C
NMITIMEN = $4200
MDMAEN   = $420B
HDMAEN   = $420C
RDNMI    = $4210
HVBJOY   = $4212
JOY1L    = $4218
DMAP0    = $4300
BBAD0    = $4301
A1T0L    = $4302
A1B0     = $4304
DAS0L    = $4305
APUIO0   = $2140
APUIO1   = $2141
APUIO2   = $2142

; ---- ROM data (filled by the editor) ----
HDR      = $02F000

; ---- WRAM variables (bank 0 mirror, DB = 0) ----
vblank_flag = $0100
joy         = $0102
px          = $0104
py          = $0106
cam_x       = $0108
cam_y       = $010A
dir         = $010C
frame       = $010E
anim_timer  = $0110
moving      = $0112
tmp         = $0114
max_x       = $0116
max_y       = $0118
cam_max_x   = $011A
cam_max_y   = $011C
half        = $011E
dma_src     = $0120
dma_bank    = $0122
dma_size    = $0124
vram_addr   = $0126
scroll_y    = $0128
apu_idx     = $012A
apu_len     = $012C
apu_len2    = $012E
oam_buf     = $0200          ; 544 bytes: $0200-$041F

.org $8000

; =============================================================================
Reset:
        sei
        clc
        xce                     ; native mode
        rep #$38                ; A16, XY16, binary mode
        ldx #$1FFF
        txs
        lda #$0000
        tcd                     ; direct page = 0
        sep #$20
        lda #$00
        pha
        plb                     ; data bank = 0
        lda #$8F
        sta INIDISP             ; forced blank
        stz NMITIMEN
        stz HDMAEN

        ; zero PPU registers $2101-$2133
        ldx #$2101
@clrppu:
        stz $0000,x
        inx
        cpx #$2134
        bne @clrppu

        ; zero WRAM $0000-$1EFF
        rep #$20
        ldx #$0000
@clrwram:
        stz $0000,x
        inx
        inx
        cpx #$1F00
        bne @clrwram
        sep #$20

        ; clear all 64 KB of VRAM (fixed-source DMA, size 0 = 65536)
        lda #$80
        sta VMAIN
        ldx #$0000
        stx VMADDL
        lda #$09
        sta DMAP0
        lda #$18
        sta BBAD0
        ldx #ZeroWord
        stx A1T0L
        stz A1B0
        ldx #$0000
        stx DAS0L
        lda #$01
        sta MDMAEN

        ; ---- load background tiles -> VRAM $0000
        rep #$20
        lda f:HDR+4
        sta dma_size
        lda #$8000
        sta dma_src
        stz vram_addr
        sep #$20
        lda #$01
        sta dma_bank
        jsr DmaToVram

        ; ---- load background map -> VRAM $4000
        rep #$20
        lda f:HDR+6
        sta dma_size
        lda #$8200
        sta dma_src
        lda #$4000
        sta vram_addr
        sep #$20
        lda #$02
        sta dma_bank
        jsr DmaToVram

        ; ---- load sprite tiles -> VRAM $6000
        rep #$20
        lda f:HDR+14
        sta dma_size
        lda #$8000
        sta dma_src
        lda #$6000
        sta vram_addr
        sep #$20
        lda #$03
        sta dma_bank
        jsr DmaToVram

        ; ---- load all 256 colors -> CGRAM
        stz CGADD
        stz DMAP0
        lda #$22
        sta BBAD0
        ldx #$8000
        stx A1T0L
        lda #$02
        sta A1B0
        ldx #$0200
        stx DAS0L
        lda #$01
        sta MDMAEN

        ; ---- music: upload sound driver + song to the audio CPU
        jsr UploadApu

        ; ---- OAM buffer: every sprite off-screen
        rep #$20
        ldx #$0000
@oamlo:
        lda #$E000              ; X = 0, Y = 224
        sta oam_buf,x
        lda #$0000
        sta oam_buf+2,x
        inx
        inx
        inx
        inx
        cpx #$0200
        bne @oamlo
        lda #$5555              ; X bit 8 set for all (off-screen), small size
@oamhi:
        sta oam_buf,x
        inx
        inx
        cpx #$0220
        bne @oamhi
        sep #$20

        ; ---- PPU setup: Mode 1, BG1 + sprites
        lda #$01
        sta BGMODE
        lda f:HDR+8
        ora #$40                ; BG1 map at VRAM $4000
        sta BG1SC
        stz BG12NBA             ; BG1 tiles at VRAM $0000
        lda f:HDR+9
        sta OBSEL
        lda #$11
        sta TM

        ; ---- game state
        rep #$20
        lda f:HDR+20
        sta px
        lda f:HDR+22
        sta py
        lda f:HDR+10
        sec
        sbc f:HDR+16
        sta max_x
        lda f:HDR+12
        sec
        sbc f:HDR+16
        sta max_y
        lda f:HDR+10
        sec
        sbc #256
        bpl @cmx
        lda #$0000
@cmx:
        sta cam_max_x
        lda f:HDR+12
        sec
        sbc #224
        bpl @cmy
        lda #$0000
@cmy:
        sta cam_max_y
        lda f:HDR+16
        lsr a
        sta half
        jsr UpdateCamera
        jsr BuildOam
        sep #$20

        jsr VideoUpdate
        lda #$0F
        sta INIDISP             ; screen on, full brightness
        lda #$81
        sta NMITIMEN            ; NMI + auto joypad read

; =============================================================================
MainLoop:
        .a8
        .i16
        wai
        lda vblank_flag
        beq MainLoop
        stz vblank_flag
@joywait:
        lda HVBJOY
        and #$01
        bne @joywait
        rep #$20
        lda JOY1L
        sta joy
        jsr GameLogic
        jsr UpdateCamera
        jsr BuildOam
        sep #$20
        bra MainLoop

; =============================================================================
; DmaToVram: copy dma_size bytes from dma_bank:dma_src to VRAM word vram_addr
; In: A8, XY16
DmaToVram:
        .a8
        .i16
        ldx dma_size
        beq @done
        stx DAS0L
        ldx vram_addr
        stx VMADDL
        ldx dma_src
        stx A1T0L
        lda dma_bank
        sta A1B0
        lda #$01
        sta DMAP0               ; 2 registers, write once ($2118/$2119)
        lda #$18
        sta BBAD0
        lda #$80
        sta VMAIN
        lda #$01
        sta MDMAEN
@done:
        rts

; =============================================================================
; VideoUpdate: OAM DMA + scroll registers. In: A8, XY16 (called during vblank)
VideoUpdate:
        .a8
        .i16
        stz OAMADDL
        stz OAMADDH
        stz DMAP0
        lda #$04
        sta BBAD0
        ldx #oam_buf
        stx A1T0L
        stz A1B0
        ldx #$0220
        stx DAS0L
        lda #$01
        sta MDMAEN
        lda cam_x
        sta BG1HOFS
        lda cam_x+1
        sta BG1HOFS
        lda scroll_y
        sta BG1VOFS
        lda scroll_y+1
        sta BG1VOFS
        rts

; =============================================================================
; GameLogic: D-pad movement + walk animation. In: A16, XY16
GameLogic:
        .a16
        .i16
        stz moving
        lda joy
        and #$0800              ; up
        beq @notUp
        lda py
        sec
        sbc f:HDR+24
        bpl @u1
        lda #$0000
@u1:
        sta py
        lda #$0003
        sta dir
        inc moving
@notUp:
        lda joy
        and #$0400              ; down
        beq @notDown
        lda py
        clc
        adc f:HDR+24
        cmp max_y
        bcc @d1
        lda max_y
@d1:
        sta py
        stz dir
        inc moving
@notDown:
        lda joy
        and #$0200              ; left
        beq @notLeft
        lda px
        sec
        sbc f:HDR+24
        bpl @l1
        lda #$0000
@l1:
        sta px
        lda #$0001
        sta dir
        inc moving
@notLeft:
        lda joy
        and #$0100              ; right
        beq @notRight
        lda px
        clc
        adc f:HDR+24
        cmp max_x
        bcc @r1
        lda max_x
@r1:
        sta px
        lda #$0002
        sta dir
        inc moving
@notRight:
        lda moving
        beq @idle
        inc anim_timer
        lda anim_timer
        cmp f:HDR+26
        bcc @done
        stz anim_timer
        inc frame
        lda frame
        cmp f:HDR+18
        bcc @done
        stz frame
        bra @done
@idle:
        stz frame
        stz anim_timer
@done:
        rts

; =============================================================================
; UpdateCamera: center on the player, clamped to the map. In: A16, XY16
UpdateCamera:
        .a16
        .i16
        lda px
        clc
        adc half
        sec
        sbc #128
        bpl @x1
        lda #$0000
@x1:
        cmp cam_max_x
        bcc @x2
        lda cam_max_x
@x2:
        sta cam_x
        lda py
        clc
        adc half
        sec
        sbc #112
        bpl @y1
        lda #$0000
@y1:
        cmp cam_max_y
        bcc @y2
        lda cam_max_y
@y2:
        sta cam_y
        dec a                   ; BG line N shows at scanline N-1
        sta scroll_y
        rts

; =============================================================================
; BuildOam: player sprite -> OAM slot 0. In: A16, XY16
BuildOam:
        .a16
        .i16
        lda f:HDR+28
        beq @done
        lda px
        sec
        sbc cam_x
        sta tmp
        lda py
        sec
        sbc cam_y               ; OBJ Y+1 lines up with BG row (VOFS+1), see UpdateCamera
        sep #$20
        sta oam_buf+1
        lda tmp
        sta oam_buf+0
        rep #$20
        lda dir
        asl a
        asl a
        clc
        adc frame
        tax
        sep #$20
        lda f:HDR+32,x
        sta oam_buf+2
        ldx dir
        lda f:HDR+48,x
        ora #$30                ; priority 3, palette 0
        sta oam_buf+3
        lda oam_buf+512
        and #$FC
        ora #$02                ; large size, X bit 8 = 0
        sta oam_buf+512
        rep #$20
@done:
        rts

; =============================================================================
; UploadApu: send the audio RAM image to the SPC700 through the IPL boot ROM
; protocol, then start it at $0200. In: A8, XY16
UploadApu:
        .a8
        .i16
        rep #$20
        lda f:HDR+56
        sta apu_len
        sep #$20
        beq @none_lo
        bra @go
@none_lo:
        lda apu_len+1
        bne @go
        rts
@go:
        rep #$20
@ready:
        lda APUIO0              ; wait for $BBAA from the IPL ROM
        cmp #$BBAA
        bne @ready
        lda apu_len
        sec
        sbc #$8000
        bpl @two_banks
        lda #$0000
@two_banks:
        sta apu_len2            ; bytes stored in bank 5
        ldx #$0200
        stx APUIO2              ; destination address
        sep #$20
        lda #$01
        sta APUIO1              ; non-zero: transfer follows
        lda #$CC
        sta APUIO0
@ack:
        cmp APUIO0
        bne @ack
        stz apu_idx

        ldx #$0000              ; bank 4: up to 32 KB
@bank4:
        cpx apu_len
        beq @finish
        cpx #$8000
        beq @bank5_start
        lda f:$048000,x
        jsr SendApuByte
        inx
        bra @bank4
@bank5_start:
        ldx #$0000
@bank5:
        cpx apu_len2
        beq @finish
        lda f:$058000,x
        jsr SendApuByte
        inx
        bra @bank5
@finish:
        ldx #$0200
        stx APUIO2              ; entry point
        stz APUIO1              ; zero: jump
        lda apu_idx
        inc a
        bne @kick
        inc a                   ; kick value must not be zero
@kick:
        sta APUIO0
@kickack:
        cmp APUIO0
        bne @kickack
        rts

SendApuByte:
        .a8
        .i16
        sta APUIO1
        lda apu_idx
        sta APUIO0
@wait:
        cmp APUIO0
        bne @wait
        inc apu_idx
        rts

; =============================================================================
Nmi:
        rep #$30
        pha
        phx
        phy
        phb
        sep #$20
        lda #$00
        pha
        plb
        lda RDNMI
        jsr VideoUpdate
        lda #$01
        sta vblank_flag
        rep #$30
        plb
        ply
        plx
        pla
        rti

EmptyHandler:
        rti

ZeroWord:
        .word $0000

; =============================================================================
; Internal header ($FFC0) - title and checksum are patched by the editor
.org $FFC0
        .ascii "SNESCURI GAME        "
        .byte $20               ; LoROM, slow
        .byte $00               ; ROM only
        .byte $08               ; 256 KB
        .byte $00               ; no SRAM
        .byte $01               ; North America
        .byte $00               ; developer id
        .byte $00               ; version
        .word $FFFF             ; checksum complement
        .word $0000             ; checksum

; ---- vectors ----
.org $FFE0
        .word $0000, $0000
        .word EmptyHandler      ; native COP
        .word EmptyHandler      ; native BRK
        .word EmptyHandler      ; native ABORT
        .word Nmi               ; native NMI
        .word $0000
        .word EmptyHandler      ; native IRQ
        .word $0000, $0000
        .word EmptyHandler      ; emu COP
        .word $0000
        .word EmptyHandler      ; emu ABORT
        .word EmptyHandler      ; emu NMI
        .word Reset             ; emu RESET
        .word EmptyHandler      ; emu IRQ / BRK
