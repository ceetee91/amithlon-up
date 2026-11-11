; Speed [DIR] [NOSAVE]
;
; Measures how fast this Amiga is, the same way on every machine, so that
; machines, kernels and settings can be compared (regress.py, test
; "speed"; docs/SPEED.md). Installed by the setup CD as C:Speed. Prints:
;
;   Speed of Amithlon, 2026-10-17 14:05
;   machine          Dell Inc. Precision M4600
;   processor        Intel(R) Core(TM) i7-2760QM CPU @ 2.40GHz
;   integer             123.4 million loops a second
;   floating point       56.7 million loops a second
;   fast memory        1234.5 MB a second copied
;   chip memory         234.5 MB a second copied
;   screen fill         345.6 million pixels a second
;   screen scroll       123.4 million pixels a second
;   text                 67.8 thousand characters a second
;   disk write           12.3 MB a second, 8 MB to Work:Speed.tmp
;   disk read            45.6 MB a second
;
;   saved            amithlon/shared/speed-Dell-Precision-M4600-2026-10-17-1405.txt
;
;   DIR     a directory to write a file of 8 MB to, read back and delete;
;           the two disk lines only come with it
;   NOSAVE  no file on the PC side, and no machine lines
;
; Everything it prints is also saved as a file of the PC side, the
; directory amithlon/shared on the stick (as PCPut does, through the x86
; half pcfile.elf, beside this program or in C:AmithlonC), named after the
; machine and the Amiga's time. The machine's and processor's names are
; Linux's (the firmware's DMI fields, /proc/cpuinfo). Without Amithlon or
; pcfile.elf only the numbers are printed. Loading pcfile.elf keeps a few
; kB of memory in use until the next start, as with PCPut.
;
; Each measurement runs a piece of work 16 times, then 4 times as often,
; and so on, until one run takes half a second; that run counts. The
; time is AmigaOS's own clock (timer.device). One loop of "integer" is
; five instructions (add, eor, rol, addq, subq) and a branch, one of
; "floating point" a multiplication and an addition of the FPU and the
; same loop counter; memory is copied 128 kB at a time with move.l, from
; one block to another of the same kind. The screen lines draw in a
; borderless window of 320x200 on the Workbench screen with graphics.library:
; RectFill of the whole window, ScrollRaster of it by one line (a blit of
; the rest and a fill of one line), and Text of 40 characters in the
; screen's font; a fill or a scroll counts as 64000 pixels. MB is 1,000,000
; bytes. Disk times include opening and closing the file.
;
; Build (mksetupcd.py does):   vasmm68k_mot -m68040 -Fhunkexe -nosym -o Speed speed.s

OpenLibrary     equ     -552
CloseLibrary    equ     -414
AllocMem        equ     -198
FreeMem         equ     -210
OpenDevice      equ     -444
CloseDevice     equ     -450
GetSysTime      equ     -66
Open            equ     -30
Close           equ     -36
Read            equ     -42
Write           equ     -48
DeleteFile      equ     -72
ReadArgs        equ     -798
FreeArgs        equ     -858
PutStr          equ     -948
VPrintf         equ     -954
AddPart         equ     -882
DateStamp       equ     -192
OpenResource    equ     -498            ; exec
StackSwap       equ     -732
RawDoFmt        equ     -522
OpenWindowTags  equ     -606            ; intuition: OpenWindowTagList
CloseWindow     equ     -72
SetAPen         equ     -342            ; graphics
RectFill        equ     -306
ScrollRaster    equ     -396
Move            equ     -240
Text            equ     -60
WaitBlit        equ     -228
WA_Left         equ     $80000064
WA_Top          equ     $80000065
WA_Width        equ     $80000066
WA_Height       equ     $80000067
WA_Borderless   equ     $80000088
WA_RPort        equ     50              ; struct Window: wd_RPort
WIDTH           equ     320
HEIGHT          equ     200
TEXTLEN         equ     40

AttnFlags       equ     296
AFF_68881       equ     4               ; bit number
MEMF_CHIP       equ     2
MEMF_FAST       equ     4
MODE_OLDFILE    equ     1005
MODE_NEWFILE    equ     1006
BLOCK           equ     131072          ; bytes copied or written at a time
CHUNKS          equ     64              ; 8 MB of disk
PER_TENTH_LOOPS equ     10              ; count * this / us = tenths of a million a second
PER_TENTH_MB    equ     BLOCK*10        ; blocks * this / us = tenths of a MB a second
STACK           equ     65536           ; the x86 half runs on this program's stack
RECORD          equ     4096            ; what is printed, to be saved
FIND_SYMBOL     equ     $dff1fc         ; where the emulator leaves its symbol lookup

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
        bne.s   .args
        move.l  #usage,d1
        jsr     PutStr(a6)
        moveq   #20,d7
        bra     closedos
.args:  moveq   #20,d7
        move.l  #record,recordat
        move.l  4.w,a6
        move.l  #STACK,d0
        moveq   #0,d1
        jsr     AllocMem(a6)
        move.l  d0,stackmem
        bne.s   .swap
        move.l  #nostack,d1
        jsr     PutStr(a6)
        bra     freeargs
.swap:  lea     stack,a0
        move.l  d0,(a0)                 ; stk_Lower
        add.l   #STACK,d0
        move.l  d0,4(a0)                ; stk_Upper
        move.l  d0,8(a0)                ; stk_Pointer
        jsr     StackSwap(a6)
        bsr.s   body
        move.l  d7,retcode
        move.l  4.w,a6
        lea     stack,a0
        jsr     StackSwap(a6)
        move.l  stackmem,a1
        move.l  #STACK,d0
        jsr     FreeMem(a6)
        move.l  retcode,d7
        bra     freeargs

; All of it, on the program's own stack. Out: d7 the return code.
body:   move.l  4.w,a6
        lea     timername,a0
        lea     timereq,a1
        moveq   #0,d0                   ; UNIT_MICROHZ
        moveq   #0,d1
        jsr     OpenDevice(a6)
        tst.l   d0
        beq.s   .timer
        move.l  #notimer,d1
        bsr     say
        moveq   #20,d7
        rts
.timer: move.l  timereq+20,timerbase    ; io_Device
        tst.l   args+4                  ; NOSAVE
        bne.s   .int
        bsr     pcside

; --- integer and floating point --------------------------------------------
.int:
        lea     intloop,a5
        bsr     measure
        moveq   #PER_TENTH_LOOPS,d5
        lea     intline,a0
        bsr     report
        move.l  4.w,a6
        btst    #AFF_68881,AttnFlags+1(a6)
        bne.s   .fpu
        move.l  #nofpu,d1
        bsr     say
        bra.s   .mem
.fpu:   lea     fpuloop,a5
        bsr     measure
        moveq   #PER_TENTH_LOOPS,d5
        lea     fpuline,a0
        bsr     report

; --- memory ------------------------------------------------------------------
.mem:   move.l  #MEMF_FAST,d4
        lea     fastline,a4
        bsr     memtest
        move.l  #MEMF_CHIP,d4
        lea     chipline,a4
        bsr     memtest

; --- screen ------------------------------------------------------------------
        bsr     screentest

; --- disk --------------------------------------------------------------------
        move.l  args,d0
        beq.s   .save
        bsr     disktest

.save:  tst.l   elf
        beq.s   .done
        bsr     save
.done:  moveq   #0,d7
        move.l  4.w,a6
        lea     timereq,a1
        jsr     CloseDevice(a6)
        rts

freeargs:
        move.l  dosbase,a6
        move.l  rdargs,d1
        jsr     FreeArgs(a6)
closedos:
        move.l  4.w,a6
        move.l  dosbase,a1
        jsr     CloseLibrary(a6)
        move.l  d7,d0
        rts
nodos:  moveq   #20,d0
        rts

; Prints the string at d1.
say:    move.l  d2,-(sp)
        moveq   #0,d2
        bsr.s   print
        move.l  (sp)+,d2
        rts

; Prints the format at d1 with the values at d2, and adds the same text to
; the record that is saved on the PC side. Changes no register.
print:  movem.l d0-d1/a0-a3/a6,-(sp)
        move.l  dosbase,a6
        jsr     VPrintf(a6)
        move.l  4(sp),d1
        move.l  recordat,a3
        cmp.l   #record+RECORD-256,a3   ; no line is longer
        bhs.s   .full
        move.l  d1,a0
        move.l  d2,a1
        lea     putchar,a2
        move.l  4.w,a6
        jsr     RawDoFmt(a6)
        move.l  recordat,a3
.end:   tst.b   (a3)+
        bne.s   .end
        subq.l  #1,a3
        move.l  a3,recordat
.full:  movem.l (sp)+,d0-d1/a0-a3/a6
        rts

putchar:
        move.b  d0,(a3)+
        rts

; Loads the x86 half and asks it for the machine's lines, which are
; printed, and for the name of the file. Leaves elf 0 if any of it fails:
; not Amithlon, no pcfile.elf, or one older than these functions.
pcside: movem.l d2-d7/a2-a6,-(sp)
        clr.l   elf
        move.l  4.w,a6
        lea     resname,a1
        jsr     OpenResource(a6)
        tst.l   d0
        beq     .none
        lea     openelfname,a0          ; the emulator's own open_elf()
        moveq   #0,d1
        bsr     symbol
        tst.l   d0
        beq     .none
        move.l  d0,a2
        move.l  #elfhere,d0             ; beside this program, or in C:AmithlonC
        moveq   #0,d1
        moveq   #0,d2
        move.l  a2,a0
        bsr     native
        tst.l   d0
        bne.s   .loaded
        move.l  #elfthere,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  a2,a0
        bsr     native
        tst.l   d0
        beq     .none
.loaded:
        move.l  d0,d7
        lea     functions,a2            ; the names, and where their addresses go
        lea     pcopen,a3
.find:  tst.b   (a2)
        beq.s   .found
        move.l  a2,a0
        move.l  d7,d1
        bsr     symbol
        tst.l   d0
        beq     .none
        or.l    #3,d0                   ; a "fast call": straight to the x86 code
        move.l  d0,(a3)+
.name:  tst.b   (a2)+
        bne.s   .name
        bra.s   .find
.found: move.l  d7,elf
        move.l  dosbase,a6
        move.l  #stamp,d1
        jsr     DateStamp(a6)
        move.l  #filename,d0
        move.l  #120,d1
        move.l  #stamp,d2
        move.l  pcname,a0
        bsr     native
        move.l  #header,d0
        move.l  #400,d1
        move.l  #stamp,d2
        move.l  pcheader,a0
        bsr     native
        move.l  #header,numbers
        move.l  #stringfmt,d1
        move.l  #numbers,d2
        bsr     print
.none:  movem.l (sp)+,d2-d7/a2-a6
        rts

; Writes the record to the file of the PC side and says where it is.
save:   movem.l d2-d7/a2-a6,-(sp)
        move.l  #filename,d0
        moveq   #1,d1
        moveq   #0,d2
        move.l  pcopen,a0
        bsr     native
        move.l  d0,d6
        bmi.s   .fail
        move.l  d6,d0
        move.l  #record,d1
        move.l  recordat,d2
        sub.l   d1,d2
        move.l  pcwrite,a0
        bsr     native
        move.l  d0,d5
        move.l  d6,d0
        moveq   #1,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        tst.l   d5
        bmi.s   .fail5
        tst.l   d0
        bmi.s   .fail
        move.l  #filename,numbers
        move.l  dosbase,a6
        move.l  #savedline,d1
        move.l  #numbers,d2
        jsr     VPrintf(a6)
        bra.s   .done
.fail5: move.l  d5,d0
.fail:  neg.l   d0
        move.l  d0,numbers
        move.l  #nosaveline,d1
        cmp.l   #2,d0                   ; ENOENT
        bne.s   .say
        move.l  #nosharedline,d1
.say:   move.l  dosbase,a6
        move.l  #numbers,d2
        jsr     VPrintf(a6)
.done:  movem.l (sp)+,d2-d7/a2-a6
        rts

; Asks the emulator for the address of a symbol: a0 its name, d1 the
; loaded x86 file it is in, or 0 for the emulator itself. Returns it in
; d0, as a "slow call" address for what is in the emulator itself.
; (As in pcfile.s.)
symbol: move.l  a0,d0
        moveq   #0,d2
        move.l  FIND_SYMBOL,d3
        and.l   #$fffffffd,d3
        or.l    #1,d3
        move.l  d3,a0
        move.l  d1,-(sp)
        bsr.s   native
        move.l  (sp)+,d1
        tst.l   d0
        beq.s   .none
        tst.l   d1
        bne.s   .none
        and.l   #$fffffffd,d0
        or.l    #1,d0
.none:  rts

; Calls x86 code: a0 its address with the emulator's mark in the lowest
; bits, d0 to d2 its arguments. Returns its result in d0.
native: movem.l d3-d7/a2-a6,-(sp)
        jsr     (a0)
        movem.l (sp)+,d3-d7/a2-a6
        rts

; Runs the work at a5 with a count in d7, 16 first, 4 times more each
; time, until a run takes half a second. Out: d7 the count, d6 the
; microseconds it took. The work may change d0-d5, a0-a4 and fp0-fp2.
measure:
        moveq   #16,d7
.again: lea     before,a0
        bsr     now
        jsr     (a5)
        lea     after,a0
        bsr     now
        bsr     elapsed
        cmp.l   #500000,d6
        bhs.s   .done
        cmp.l   #$10000000,d7
        bhs.s   .done
        lsl.l   #2,d7
        bra.s   .again
.done:  rts

; Reads the clock into the timeval at a0.
now:    move.l  a6,-(sp)
        move.l  timerbase,a6
        jsr     GetSysTime(a6)
        move.l  (sp)+,a6
        rts

; d6 = microseconds from "before" to "after", at least 1.
elapsed:
        move.l  after,d6
        sub.l   before,d6
        mulu.l  #1000000,d6
        add.l   after+4,d6
        sub.l   before+4,d6
        bne.s   .ok
        moveq   #1,d6
.ok:    rts

; Prints the line whose format is at a0: d7 * d5 / d6 tenths, as a number
; with one decimal.
report: move.l  d7,d0
        mulu.l  d5,d1:d0
        divu.l  d6,d1:d0
        divul.l #10,d1:d0
        movem.l d0/d1,numbers
        move.l  a0,d1
        move.l  #numbers,d2
        bra     print

intloop:
        move.l  d7,d0
        moveq   #1,d1
        moveq   #0,d2
        moveq   #0,d3
.loop:  add.l   d1,d2
        eor.l   d2,d3
        rol.l   #3,d3
        addq.l  #1,d1
        subq.l  #1,d0
        bne.s   .loop
        move.l  d3,sink
        rts

; x = x * 0.999 + 0.001, which stays near 1.
fpuloop:
        move.l  d7,d0
        fmove.d #0.999,fp1
        fmove.d #0.001,fp2
        fmove.l #1,fp0
.loop:  fmul.x  fp1,fp0
        fadd.x  fp2,fp0
        subq.l  #1,d0
        bne.s   .loop
        fmove.s fp0,sink
        rts

; Copies between two blocks of memory of the kind in d4 (AllocMem flags);
; prints the line at a4, or that there is no such memory.
memtest:
        move.l  4.w,a6
        move.l  #BLOCK*2,d0
        move.l  d4,d1
        jsr     AllocMem(a6)
        move.l  d0,block
        bne.s   .got
        move.l  a4,d1
        add.l   #nomemory-fastline,d1   ; the "none" line follows each format
        bsr     say
        rts
.got:   lea     copyloop,a5
        bsr     measure
        move.l  #PER_TENTH_MB,d5
        move.l  a4,a0
        bsr     report
        move.l  4.w,a6
        move.l  block,a1
        move.l  #BLOCK*2,d0
        jsr     FreeMem(a6)
        rts

copyloop:
        move.l  d7,d0
.block: move.l  block,a0
        lea     BLOCK(a0),a1
        move.w  #BLOCK/32-1,d1
.copy:  move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        move.l  (a0)+,(a1)+
        dbf     d1,.copy
        subq.l  #1,d0
        bne.s   .block
        rts

; Opens the window and measures filling, scrolling and text in it.
screentest:
        move.l  4.w,a6
        lea     intuiname,a1
        moveq   #36,d0
        jsr     OpenLibrary(a6)
        move.l  d0,intuibase
        beq     .none
        lea     gfxname,a1
        moveq   #36,d0
        jsr     OpenLibrary(a6)
        move.l  d0,gfxbase
        beq     .nogfx
        move.l  intuibase,a6
        sub.l   a0,a0
        lea     windowtags,a1
        jsr     OpenWindowTags(a6)
        move.l  d0,window
        beq     .nowin
        move.l  d0,a0
        move.l  WA_RPort(a0),rport
        lea     fillloop,a5
        bsr     measure
        move.l  #WIDTH*HEIGHT*10,d5     ; pixels, tenths of a million a second
        lea     fillline,a0
        bsr     report
        lea     scrollloop,a5
        bsr     measure
        move.l  #WIDTH*HEIGHT*10,d5
        lea     scrollline,a0
        bsr     report
        lea     textloop,a5
        bsr     measure
        move.l  #TEXTLEN*10000,d5       ; characters, tenths of a thousand
        lea     textline,a0
        bsr     report
        move.l  intuibase,a6
        move.l  window,a0
        jsr     CloseWindow(a6)
        bra.s   .close
.nowin: move.l  #nowindow,d1
        bsr     say
.close: move.l  4.w,a6
        move.l  gfxbase,a1
        jsr     CloseLibrary(a6)
.nogfx: move.l  4.w,a6
        move.l  intuibase,a1
        jsr     CloseLibrary(a6)
        rts
.none:  move.l  #nowindow,d1
        bra     say

fillloop:
        move.l  a6,-(sp)
        move.l  gfxbase,a6
        move.l  d7,d4
.loop:  move.l  rport,a1
        move.l  d4,d0
        and.l   #3,d0
        jsr     SetAPen(a6)
        move.l  rport,a1
        moveq   #0,d0
        moveq   #0,d1
        move.l  #WIDTH-1,d2
        move.l  #HEIGHT-1,d3
        jsr     RectFill(a6)
        subq.l  #1,d4
        bne.s   .loop
        jsr     WaitBlit(a6)
        move.l  (sp)+,a6
        rts

scrollloop:
        move.l  a6,-(sp)
        move.l  gfxbase,a6
        move.l  d7,-(sp)
.loop:  move.l  rport,a1
        moveq   #0,d0                   ; dx
        moveq   #1,d1                   ; dy
        moveq   #0,d2
        moveq   #0,d3
        move.l  #WIDTH-1,d4
        move.l  #HEIGHT-1,d5
        jsr     ScrollRaster(a6)
        subq.l  #1,(sp)
        bne.s   .loop
        addq.l  #4,sp
        jsr     WaitBlit(a6)
        move.l  (sp)+,a6
        rts

textloop:
        move.l  a6,-(sp)
        move.l  gfxbase,a6
        move.l  d7,d4
.loop:  move.l  rport,a1
        moveq   #0,d0
        move.l  d4,d1
        and.l   #$7f,d1
        add.l   #20,d1                  ; lines 20 to 147
        jsr     Move(a6)
        move.l  rport,a1
        lea     sample,a0
        moveq   #TEXTLEN,d0
        jsr     Text(a6)
        subq.l  #1,d4
        bne.s   .loop
        jsr     WaitBlit(a6)
        move.l  (sp)+,a6
        rts

; Writes CHUNKS blocks to DIR/Speed.tmp, reads them back, deletes the file.
disktest:
        move.l  4.w,a6
        move.l  #BLOCK,d0
        moveq   #0,d1
        jsr     AllocMem(a6)
        move.l  d0,block
        beq     .nomem
        move.l  dosbase,a6
        move.l  args,a0
        lea     path,a1
        move.w  #200,d0
.name:  move.b  (a0)+,(a1)+             ; DIR, at most 200 characters
        dbeq    d0,.name
        clr.b   (a1)
        move.l  #path,d1
        move.l  #tmpname,d2
        move.l  #256,d3
        jsr     AddPart(a6)
        ; write
        lea     before,a0
        bsr     now
        move.l  #path,d1
        move.l  #MODE_NEWFILE,d2
        jsr     Open(a6)
        move.l  d0,d4
        beq     .fail
        moveq   #CHUNKS-1,d5
.write: move.l  d4,d1
        move.l  block,d2
        move.l  #BLOCK,d3
        jsr     Write(a6)
        cmp.l   #BLOCK,d0
        bne     .wfail
        dbf     d5,.write
        move.l  d4,d1
        jsr     Close(a6)
        lea     after,a0
        bsr     now
        bsr     elapsed
        moveq   #CHUNKS,d7
        move.l  #PER_TENTH_MB,d5
        lea     writeline,a0
        move.l  #path,numbers+8
        bsr     reportpath
        ; read
        lea     before,a0
        bsr     now
        move.l  #path,d1
        move.l  #MODE_OLDFILE,d2
        jsr     Open(a6)
        move.l  d0,d4
        beq     .fail
        moveq   #CHUNKS-1,d5
.read:  move.l  d4,d1
        move.l  block,d2
        move.l  #BLOCK,d3
        jsr     Read(a6)
        cmp.l   #BLOCK,d0
        bne     .wfail
        dbf     d5,.read
        move.l  d4,d1
        jsr     Close(a6)
        lea     after,a0
        bsr     now
        bsr     elapsed
        moveq   #CHUNKS,d7
        move.l  #PER_TENTH_MB,d5
        lea     readline,a0
        bsr     report
        bra.s   .delete
.wfail: move.l  d4,d1
        jsr     Close(a6)
.fail:  move.l  #path,numbers
        move.l  #diskfail,d1
        move.l  #numbers,d2
        bsr     print
.delete:
        move.l  #path,d1
        jsr     DeleteFile(a6)
        move.l  4.w,a6
        move.l  block,a1
        move.l  #BLOCK,d0
        jsr     FreeMem(a6)
        rts
.nomem: move.l  #nodiskmem,d1
        bra     say

; report, with the path as the line's third value.
reportpath:
        move.l  d7,d0
        mulu.l  d5,d1:d0
        divu.l  d6,d1:d0
        divul.l #10,d1:d0
        movem.l d0/d1,numbers
        move.l  a0,d1
        move.l  #numbers,d2
        bra     print

        section data,data
dosname:        dc.b    'dos.library',0
intuiname:      dc.b    'intuition.library',0
gfxname:        dc.b    'graphics.library',0
sample:         dc.b    'The quick brown fox jumps over the lazy '
fillline:       dc.b    'screen fill      %5ld.%ld million pixels a second',10,0
scrollline:     dc.b    'screen scroll    %5ld.%ld million pixels a second',10,0
textline:       dc.b    'text             %5ld.%ld thousand characters a second',10,0
nowindow:       dc.b    'screen             no window could be opened on the Workbench screen',10,0
timername:      dc.b    'timer.device',0
template:       dc.b    'DIR,NOSAVE/S',0
tmpname:        dc.b    'Speed.tmp',0
usage:          dc.b    'Speed [DIR] [NOSAVE]: measures how fast this Amiga is; with DIR also its disk',10,0
nostack:        dc.b    'Speed: not enough memory',10,0
resname:        dc.b    'amithlon.resource',0
openelfname:    dc.b    'open_elf',0
elfhere:        dc.b    'PROGDIR:pcfile.elf',0
elfthere:       dc.b    'C:AmithlonC/pcfile.elf',0
; In the order of the addresses from pcopen on.
functions:      dc.b    'pc_open',0,'pc_write',0,'pc_close',0,'pc_speed_name',0,'pc_speed_header',0,0
stringfmt:      dc.b    '%s',0
savedline:      dc.b    'saved            amithlon/shared/%s',10,0
nosaveline:     dc.b    'not saved        Linux error %ld on the PC side',10,0
nosharedline:   dc.b    'not saved        there is no shared directory on the PC side',10,0
notimer:        dc.b    'Speed: timer.device could not be opened',10,0
nofpu:          dc.b    'floating point      none: no FPU',10,0
intline:        dc.b    'integer          %5ld.%ld million loops a second',10,0
fpuline:        dc.b    'floating point   %5ld.%ld million loops a second',10,0
fastline:       dc.b    'fast memory      %5ld.%ld MB a second copied',10,0
nomemory:       dc.b    'fast memory        none: 256 kB could not be had',10,0
chipline:       dc.b    'chip memory      %5ld.%ld MB a second copied',10,0
                dc.b    'chip memory        none: 256 kB could not be had',10,0
writeline:      dc.b    'disk write       %5ld.%ld MB a second, 8 MB to %s',10,0
readline:       dc.b    'disk read        %5ld.%ld MB a second',10,0
diskfail:       dc.b    'disk               %s could not be written or read back',10,0
nodiskmem:      dc.b    'disk               128 kB could not be had',10,0

        even
windowtags:     dc.l    WA_Left,40,WA_Top,40,WA_Width,WIDTH,WA_Height,HEIGHT,WA_Borderless,1,0

        section bss,bss
intuibase:      ds.l    1
gfxbase:        ds.l    1
window:         ds.l    1
rport:          ds.l    1
dosbase:        ds.l    1
timerbase:      ds.l    1
rdargs:         ds.l    1
args:           ds.l    2
retcode:        ds.l    1
stackmem:       ds.l    1
stack:          ds.l    3               ; struct StackSwapStruct
elf:            ds.l    1
pcopen:         ds.l    1
pcwrite:        ds.l    1
pcclose:        ds.l    1
pcname:         ds.l    1
pcheader:       ds.l    1
stamp:          ds.l    3               ; struct DateStamp
recordat:       ds.l    1
filename:       ds.b    120
header:         ds.b    400
record:         ds.b    RECORD
block:          ds.l    1
sink:           ds.l    1
numbers:        ds.l    3
before:         ds.l    2
after:          ds.l    2
timereq:        ds.b    40
path:           ds.b    256
