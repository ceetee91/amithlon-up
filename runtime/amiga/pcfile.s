; PCGet NAME [TO]     copy a file of the PC side to the Amiga
; PCPut FROM [AS]     copy an Amiga file to the PC side
; PCDir               list the files of the PC side
;
; "The PC side" is one directory that Linux has, and that other computers
; see too: amithlon/shared on the USB stick the PC was started from
; (docs/REAL_HARDWARE.md, "Exchanging files"). In the virtual machine it is
; a FAT image that boot.py attaches (--shared).
;
;   NAME   the file's name there; it may be long, and may have "/" for a
;          directory inside the shared one
;   TO     where it goes on the Amiga (default: a file of the same name in
;          the current directory)
;   FROM   the Amiga file
;   AS     its name on the PC side (default: the same name)
;
; The files are read and written by Linux: the 68k program has the
; emulator load its x86 half, pcfile.elf (amiga/pcfile_x86.c), from the
; directory this program is in or from C:AmithlonC, and calls its
; functions, as Amithlon's own "xcat" does. A file is copied in pieces of
; 64 kB. The return code is 0, or 20 with a line that says what failed.
;
; x86 code that AmigaOS loads runs on the stack of the 68k program, and
; the emulator's own commands ask for a Shell with 10000 bytes of stack
; for it. This program brings its own stack instead.
;
; Build, one program for each MODE (mksetupcd.py does):
;   vasmm68k_mot -Fhunkexe -nosym -DMODE=0 -o PCGet pcfile.s
;   vasmm68k_mot -Fhunkexe -nosym -DMODE=1 -o PCPut pcfile.s
;   vasmm68k_mot -Fhunkexe -nosym -DMODE=2 -o PCDir pcfile.s

GET             equ     0
PUT             equ     1
DIR             equ     2

OpenLibrary     equ     -552
CloseLibrary    equ     -414
OpenResource    equ     -498
AllocMem        equ     -198
FreeMem         equ     -210
StackSwap       equ     -732
Open            equ     -30
Close           equ     -36
Read            equ     -42
Write           equ     -48
Output          equ     -60
IoErr           equ     -132
ReadArgs        equ     -798
FreeArgs        equ     -858
FilePart        equ     -870
PrintFault      equ     -474
VPrintf         equ     -954

MODE_OLDFILE    equ     1005
MODE_NEWFILE    equ     1006
PIECE           equ     65536
STACK           equ     65536
FIND_SYMBOL     equ     $dff1fc         ; where the emulator leaves its symbol lookup

        section code,code
start:  move.l  4.w,a6
        moveq   #20,d0
        move.l  d0,retcode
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
        jsr     IoErr(a6)
        move.l  d0,d1
        move.l  #program,d2
        jsr     PrintFault(a6)
        bra     closedos
.args:  move.l  4.w,a6
        lea     resname,a1
        jsr     OpenResource(a6)
        tst.l   d0
        bne.s   .here
        lea     notamithlon,a0
        bsr     say
        bra     freeargs
.here:  move.l  #PIECE+STACK,d0
        move.l  #$10001,d1              ; MEMF_PUBLIC|MEMF_CLEAR
        jsr     AllocMem(a6)
        move.l  d0,buffer
        bne.s   .swap
        lea     nomemory,a0
        bsr     say
        bra     freeargs
.swap:  lea     stack,a0
        add.l   #PIECE,d0
        move.l  d0,(a0)                 ; stk_Lower
        add.l   #STACK,d0
        move.l  d0,4(a0)                ; stk_Upper
        move.l  d0,8(a0)                ; stk_Pointer
        jsr     StackSwap(a6)
        bsr     work
        move.l  4.w,a6
        lea     stack,a0
        jsr     StackSwap(a6)
        move.l  buffer,a1
        move.l  #PIECE+STACK,d0
        jsr     FreeMem(a6)
freeargs:
        move.l  dosbase,a6
        move.l  rdargs,d1
        jsr     FreeArgs(a6)
closedos:
        move.l  4.w,a6
        move.l  dosbase,a1
        jsr     CloseLibrary(a6)
nodos:  move.l  retcode,d0
        rts

; Everything that needs the x86 half, on the stack made for it.
work:   movem.l d2-d7/a2-a6,-(sp)
        lea     openelfname,a0          ; the emulator's own open_elf()
        moveq   #0,d1
        bsr     symbol
        tst.l   d0
        beq     .noelf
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
        beq     .noelf
.loaded:
        move.l  d0,elf
        lea     functions,a2            ; the names, and where their addresses go
        lea     pcopen,a3
.find:  tst.b   (a2)
        beq.s   .found
        move.l  a2,a0
        move.l  elf,d1
        bsr     symbol
        tst.l   d0
        beq     .noelf
        or.l    #3,d0                   ; a "fast call": straight to the x86 code
        move.l  d0,(a3)+
.name:  tst.b   (a2)+
        bne.s   .name
        bra.s   .find
.found:

        ifeq    MODE-DIR
        move.l  buffer,d0
        move.l  #PIECE,d1
        moveq   #0,d2
        move.l  pclist,a0
        bsr     native
        move.l  d0,d5
        bmi     .pcfail
        move.l  dosbase,a6
        jsr     Output(a6)
        move.l  d0,d1
        move.l  buffer,d2
        move.l  d5,d3
        jsr     Write(a6)
        clr.l   retcode
        bra     .done
        endc

        ifeq    MODE-GET
        move.l  args,d0                 ; NAME
        move.l  d0,pcname
        move.l  args+4,d7               ; TO
        bne.s   .gto
        move.l  dosbase,a6
        move.l  d0,d1
        jsr     FilePart(a6)
        move.l  d0,d7
.gto:   move.l  d7,amiganame
        move.l  pcname,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  pcopen,a0
        bsr     native
        move.l  d0,d6                   ; the Linux descriptor
        bmi     .pcfail
        move.l  dosbase,a6
        move.l  d7,d1
        move.l  #MODE_NEWFILE,d2
        jsr     Open(a6)
        move.l  d0,d7                   ; the AmigaDOS file handle
        beq     .amigafail1
        moveq   #0,d4                   ; bytes so far
.gloop: move.l  d6,d0
        move.l  buffer,d1
        move.l  #PIECE,d2
        move.l  pcread,a0
        bsr     native
        move.l  d0,d5
        bmi     .pcfail2
        beq.s   .gend
        move.l  dosbase,a6
        move.l  d7,d1
        move.l  buffer,d2
        move.l  d5,d3
        jsr     Write(a6)
        cmp.l   d5,d0
        bne     .amigafail2
        add.l   d5,d4
        bra.s   .gloop
.gend:  move.l  dosbase,a6
        move.l  d7,d1
        jsr     Close(a6)
        move.l  d6,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        endc

        ifeq    MODE-PUT
        move.l  args,d7                 ; FROM
        move.l  d7,amiganame
        move.l  args+4,d0               ; AS
        bne.s   .pas
        move.l  dosbase,a6
        move.l  d7,d1
        jsr     FilePart(a6)
.pas:   move.l  d0,pcname
        move.l  dosbase,a6
        move.l  d7,d1
        move.l  #MODE_OLDFILE,d2
        jsr     Open(a6)
        move.l  d0,d7
        beq     .amigafail0
        move.l  pcname,d0
        moveq   #1,d1
        moveq   #0,d2
        move.l  pcopen,a0
        bsr     native
        move.l  d0,d6
        bmi     .pcfail1
        moveq   #0,d4
.ploop: move.l  dosbase,a6
        move.l  d7,d1
        move.l  buffer,d2
        move.l  #PIECE,d3
        jsr     Read(a6)
        move.l  d0,d5
        bmi     .amigafail2
        beq.s   .pend
        move.l  d6,d0
        move.l  buffer,d1
        move.l  d5,d2
        move.l  pcwrite,a0
        bsr     native
        tst.l   d0
        bmi     .pcfail2
        add.l   d5,d4
        bra.s   .ploop
.pend:  move.l  dosbase,a6
        move.l  d7,d1
        jsr     Close(a6)
        move.l  d6,d0
        moveq   #1,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        tst.l   d0
        bmi     .pcfail
        endc

        ifne    MODE-DIR
        lea     values,a0               ; "NAME: n bytes ..."
        move.l  pcname,(a0)
        move.l  d4,4(a0)
        move.l  dosbase,a6
        move.l  #copied,d1
        move.l  #values,d2
        jsr     VPrintf(a6)
        clr.l   retcode
        bra     .done

; What can go wrong, with the files that are open at each point.
.amigafail2:
        move.l  dosbase,a6
        jsr     IoErr(a6)
        move.l  d0,d5
        move.l  d6,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        move.l  dosbase,a6
        move.l  d7,d1
        jsr     Close(a6)
        bra.s   .amigasay
.amigafail1:
        jsr     IoErr(a6)
        move.l  d0,d5
        move.l  d6,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        bra.s   .amigasay
.amigafail0:
        jsr     IoErr(a6)
        move.l  d0,d5
.amigasay:
        move.l  dosbase,a6
        move.l  d5,d1
        move.l  amiganame,d2
        jsr     PrintFault(a6)
        bra     .done
.pcfail2:
        move.l  d0,d5
        move.l  d6,d0
        moveq   #0,d1
        moveq   #0,d2
        move.l  pcclose,a0
        bsr     native
        move.l  d5,d0
.pcfail1:
        move.l  d0,d5
        move.l  dosbase,a6
        move.l  d7,d1
        jsr     Close(a6)
        move.l  d5,d0
        endc

; d0: a negative Linux error number.
.pcfail:
        neg.l   d0
        lea     values,a1
        move.l  pcname,(a1)
        move.l  d0,4(a1)
        lea     errors,a0               ; the number and its text; 0 ends the list
.error: move.b  (a0)+,d1
        beq.s   .text
        cmp.b   d0,d1
        beq.s   .text
.skip:  tst.b   (a0)+
        bne.s   .skip
        bra.s   .error
.text:  move.l  a0,8(a1)
        move.l  dosbase,a6
        move.l  #pcfailed,d1
        move.l  #values,d2
        jsr     VPrintf(a6)
        bra.s   .done
.noelf: lea     noelf,a0
        bsr     say
.done:  movem.l (sp)+,d2-d7/a2-a6
        rts

; Asks the emulator for the address of a symbol: a0 its name, d1 the
; loaded x86 file it is in, or 0 for the emulator itself. Returns it in
; d0, as a "slow call" address for what is in the emulator itself.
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

; Prints the text at a0.
say:    move.l  a6,-(sp)
        move.l  dosbase,a6
        move.l  a0,d1
        moveq   #0,d2
        jsr     VPrintf(a6)
        move.l  (sp)+,a6
        rts

        section data,data
dosname:        dc.b    'dos.library',0
resname:        dc.b    'amithlon.resource',0
openelfname:    dc.b    'open_elf',0
elfhere:        dc.b    'PROGDIR:pcfile.elf',0
elfthere:       dc.b    'C:AmithlonC/pcfile.elf',0
; In the order of the addresses from pcopen on.
functions:      dc.b    'pc_open',0,'pc_read',0,'pc_write',0,'pc_close',0,'pc_list',0,0
        ifeq    MODE-GET
program:        dc.b    'PCGet',0
template:       dc.b    'NAME/A,TO',0
copied:         dc.b    '%s: %lu bytes copied from the PC side',10,0
        endc
        ifeq    MODE-PUT
program:        dc.b    'PCPut',0
template:       dc.b    'FROM/A,AS',0
copied:         dc.b    '%s: %lu bytes copied to the PC side',10,0
        endc
        ifeq    MODE-DIR
program:        dc.b    'PCDir',0
template:       dc.b    0
        endc
notamithlon:    dc.b    'This command needs Amithlon: it works on the files of the PC side.',10,0
nomemory:       dc.b    'Not enough memory.',10,0
noelf:          dc.b    'pcfile.elf could not be loaded; it belongs beside this command or in C:AmithlonC.',10,0
pcfailed:       dc.b    '%s: failed on the PC side (Linux error %ld%s)',10,0
errors:         dc.b    2,': there is no such file, or no shared directory',0
                dc.b    5,': the medium could not be read or written',0
                dc.b    13,': not permitted',0
                dc.b    20,': part of the name is not a directory',0
                dc.b    21,': that is a directory',0
                dc.b    28,': the medium is full',0
                dc.b    30,': the medium is read-only',0
                dc.b    36,': not a name inside the shared directory',0
                dc.b    0,0

        section bss,bss
dosbase:        ds.l    1
rdargs:         ds.l    1
args:           ds.l    2
retcode:        ds.l    1
buffer:         ds.l    1
elf:            ds.l    1
pcopen:         ds.l    1
pcread:         ds.l    1
pcwrite:        ds.l    1
pcclose:        ds.l    1
pclist:         ds.l    1
pcname:         ds.l    1
amiganame:      ds.l    1
stack:          ds.l    3               ; struct StackSwapStruct
values:         ds.l    3
