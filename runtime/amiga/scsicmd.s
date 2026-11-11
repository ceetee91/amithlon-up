; scsicmd DEVICE UNIT CDB [READ n] [WRITE hex] [FILL n]
;
; A test program for the CD-ROM path (regress.py, tests "cdcmd" and
; "cdstrict"), not part of the setup CD. It sends one SCSI command to a
; device with HD_SCSICMD, as CD file systems, players and writing programs
; do, and prints what came back:
;
;   scsicmd cdrom.device 0 120000002400 READ 36      INQUIRY
;   scsicmd cdrom.device 0 1b0000000200              START STOP UNIT: eject
;   scsicmd cdrom.device 0 150000000c00 WRITE 0000..  MODE SELECT with data
;   scsicmd cdrom.device 0 2a000000000000002000 FILL 65536
;
;   CDB      the command, as hexadecimal digits, 6 to 16 bytes
;   READ n   the command reads n bytes from the device
;   WRITE h  the command sends these bytes (hexadecimal, at most 4096)
;   FILL n   the command sends n bytes: 0, 7, 14 ... (each 7 more than the
;            one before, modulo 256); with WRITE, those bytes come first
;
; Three lines are printed:
;
;   SCSICMD io=E status=S actual=A cmdactual=C senseactual=N sum=X
;   SENSE hh hh ...      the sense data, if any
;   DATA hh hh ...       the first 64 bytes that were read
;
; E is io_Error (decimal; 45 is HFERR_BadStatus), S the SCSI status in
; hexadecimal (2 is CHECK CONDITION), A the bytes transferred, X the sum of
; all n bytes of the READ buffer in hexadecimal.
;
; Build:   vasmm68k_mot -Fhunkexe -nosym -o scsicmd scsicmd.s
; regress.py carries the assembled program; if this file changes, put the
; new one there (the comment at SCSICMD says how).

OpenLibrary     equ     -552
CloseLibrary    equ     -414
AllocMem        equ     -198
FreeMem         equ     -210
CreateMsgPort   equ     -666
DeleteMsgPort   equ     -672
CreateIORequest equ     -654
DeleteIORequest equ     -660
OpenDevice      equ     -444
CloseDevice     equ     -450
DoIO            equ     -456
ReadArgs        equ     -798
FreeArgs        equ     -858
PutStr          equ     -948
VPrintf         equ     -954

; Registers: d5 bytes of data, d6 scsi_Flags (3 read, 2 write; both with
; automatic sense), a6 library base.
        section code,code
start:  move.l  4.w,a6
        lea     dosname,a1
        moveq   #36,d0
        jsr     OpenLibrary(a6)
        move.l  d0,dosbase
        beq     nodos
        move.l  d0,a6
        move.l  #template,d1
        move.l  #args,d2
        moveq   #0,d3
        jsr     ReadArgs(a6)
        move.l  d0,rdargs
        beq     closedos

        move.l  args+8,a0               ; the command
        lea     cdb,a1
        moveq   #16,d1
        bsr     gethex
        move.w  d0,cmd+16               ; scsi_CmdLength

        moveq   #0,d5
        moveq   #3,d6
        move.l  args+12,d0              ; READ
        beq.s   .noread
        move.l  d0,a0
        move.l  (a0),d5
        bra.s   .alloc
.noread:
        move.l  args+16,d0              ; WRITE or FILL
        or.l    args+20,d0
        beq.s   .alloc
        moveq   #2,d6
        move.l  args+20,d0
        beq.s   .alloc
        move.l  d0,a0
        move.l  (a0),d5
.alloc: move.l  d5,d0
        add.l   #4096,d0
        move.l  d0,bufsize
        move.l  #$10001,d1              ; MEMF_PUBLIC|MEMF_CLEAR
        move.l  4.w,a6
        jsr     AllocMem(a6)
        move.l  d0,buffer
        beq     freeargs

        cmp.b   #2,d6                   ; the data to send
        bne.s   .port
        move.l  d0,a0
        move.l  d5,d1
        moveq   #0,d0
        bra.s   .fill2
.fill1: move.b  d0,(a0)+
        addq.b  #7,d0
.fill2: subq.l  #1,d1
        bpl.s   .fill1
        move.l  args+16,d0
        beq.s   .port
        move.l  d0,a0
        move.l  buffer,a1
        move.l  #4096,d1
        bsr     gethex
        tst.l   args+20
        bne.s   .port
        move.l  d0,d5                   ; without FILL: just these bytes

.port:  move.l  4.w,a6
        jsr     CreateMsgPort(a6)
        move.l  d0,port
        beq     freebuf
        move.l  d0,a0
        moveq   #48,d0                  ; sizeof(struct IOStdReq)
        jsr     CreateIORequest(a6)
        move.l  d0,ioreq
        beq     freeport
        move.l  args,a0
        move.l  args+4,a1
        move.l  (a1),d0
        move.l  ioreq,a1
        moveq   #0,d1
        jsr     OpenDevice(a6)
        tst.l   d0
        bne     noopen

        lea     cmd,a0                  ; struct SCSICmd
        move.l  buffer,(a0)             ; scsi_Data
        move.l  d5,4(a0)                ; scsi_Length
        move.l  #cdb,12(a0)             ; scsi_Command
        move.b  d6,20(a0)               ; scsi_Flags
        move.l  #sense,22(a0)           ; scsi_SenseData
        move.w  #32,26(a0)              ; scsi_SenseLength
        move.l  ioreq,a1
        move.w  #28,28(a1)              ; io_Command = HD_SCSICMD
        move.l  a0,40(a1)               ; io_Data
        moveq   #30,d0
        move.l  d0,36(a1)               ; io_Length
        jsr     DoIO(a6)

        ext.w   d0
        ext.l   d0
        lea     values,a2
        move.l  d0,(a2)+                ; io_Error
        lea     cmd,a0
        moveq   #0,d0
        move.b  21(a0),d0
        move.l  d0,(a2)+                ; scsi_Status
        move.l  8(a0),(a2)+             ; scsi_Actual
        moveq   #0,d0
        move.w  18(a0),d0
        move.l  d0,(a2)+                ; scsi_CmdActual
        move.w  28(a0),d0
        move.l  d0,(a2)+                ; scsi_SenseActual
        move.l  buffer,a1               ; the sum of the buffer
        move.l  d5,d1
        moveq   #0,d0
        moveq   #0,d2
        bra.s   .sum2
.sum1:  move.b  (a1)+,d2
        add.l   d2,d0
.sum2:  subq.l  #1,d1
        bpl.s   .sum1
        move.l  d0,(a2)+
        move.l  dosbase,a6
        move.l  #result,d1
        move.l  #values,d2
        jsr     VPrintf(a6)

        lea     cmd,a0
        moveq   #0,d0
        move.w  28(a0),d0
        cmp.w   #32,d0
        bls.s   .sense
        moveq   #32,d0
.sense: lea     sense,a0
        lea     sensetext,a1
        bsr     showhex
        cmp.b   #3,d6
        bne.s   .close
        move.l  d5,d0
        moveq   #64,d1
        cmp.l   d1,d0
        bls.s   .data
        move.l  d1,d0
.data:  move.l  buffer,a0
        lea     datatext,a1
        bsr     showhex

.close: move.l  4.w,a6
        move.l  ioreq,a1
        jsr     CloseDevice(a6)
        bra.s   delio
noopen: move.l  d0,values
        move.l  dosbase,a6
        move.l  #openfail,d1
        move.l  #values,d2
        jsr     VPrintf(a6)
delio:  move.l  4.w,a6
        move.l  ioreq,a0
        jsr     DeleteIORequest(a6)
freeport:
        move.l  4.w,a6
        move.l  port,a0
        jsr     DeleteMsgPort(a6)
freebuf:
        move.l  4.w,a6
        move.l  buffer,a1
        move.l  bufsize,d0
        jsr     FreeMem(a6)
freeargs:
        move.l  dosbase,a6
        move.l  rdargs,d1
        jsr     FreeArgs(a6)
closedos:
        move.l  4.w,a6
        move.l  dosbase,a1
        jsr     CloseLibrary(a6)
        moveq   #0,d0
        rts
nodos:  moveq   #20,d0
        rts

; Hexadecimal digits at a0 to bytes at a1, at most d1 of them. Returns the
; number of bytes in d0.
gethex: movem.l d2-d3,-(sp)
        moveq   #0,d0
.next:  cmp.l   d1,d0
        bhs.s   .done
        bsr.s   .digit
        bmi.s   .done
        move.b  d2,d3
        lsl.b   #4,d3
        bsr.s   .digit
        bmi.s   .done
        or.b    d2,d3
        move.b  d3,(a1)+
        addq.l  #1,d0
        bra.s   .next
.done:  movem.l (sp)+,d2-d3
        rts
.digit: moveq   #0,d2
        move.b  (a0)+,d2
        cmp.b   #'0',d2
        blo.s   .bad
        cmp.b   #'9',d2
        bls.s   .dec
        or.b    #$20,d2
        cmp.b   #'a',d2
        blo.s   .bad
        cmp.b   #'f',d2
        bhi.s   .bad
        sub.b   #'a'-10,d2
        bra.s   .good
.dec:   sub.b   #'0',d2
.good:  tst.l   d2
        rts
.bad:   subq.l  #1,a0
        moveq   #-1,d2
        rts

; Prints the text at a1 and then d0 bytes at a0 in hexadecimal, on a line.
showhex:
        movem.l d2-d3/a2-a3,-(sp)
        lea     line,a2
.text:  move.b  (a1)+,(a2)+
        bne.s   .text
        subq.l  #1,a2
        lea     digits,a3
        bra.s   .hex2
.hex1:  moveq   #0,d2
        move.b  (a0)+,d2
        move.l  d2,d3
        lsr.b   #4,d3
        move.b  0(a3,d3.w),(a2)+
        and.w   #15,d2
        move.b  0(a3,d2.w),(a2)+
        move.b  #' ',(a2)+
.hex2:  subq.l  #1,d0
        bpl.s   .hex1
        move.b  #10,(a2)+
        clr.b   (a2)
        move.l  dosbase,a6
        move.l  #line,d1
        jsr     PutStr(a6)
        movem.l (sp)+,d2-d3/a2-a3
        rts

        section data,data
dosname:        dc.b    'dos.library',0
template:       dc.b    'DEVICE/A,UNIT/N/A,CDB/A,READ/K/N,WRITE/K,FILL/K/N',0
result:         dc.b    'SCSICMD io=%ld status=%lx actual=%ld cmdactual=%ld senseactual=%ld sum=%lx',10,0
openfail:       dc.b    'SCSICMD OpenDevice failed: %ld',10,0
sensetext:      dc.b    'SENSE ',0
datatext:       dc.b    'DATA ',0
digits:         dc.b    '0123456789abcdef'

        section bss,bss
dosbase:        ds.l    1
rdargs:         ds.l    1
args:           ds.l    6
port:           ds.l    1
ioreq:          ds.l    1
buffer:         ds.l    1
bufsize:        ds.l    1
values:         ds.l    6
cmd:            ds.b    30              ; struct SCSICmd
cdb:            ds.b    16
sense:          ds.b    32
line:           ds.b    240
