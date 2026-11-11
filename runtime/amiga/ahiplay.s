; ahiplay MODE FILE
;
; A test program for docs/SOUND.md, not part of the setup CD. It plays a
; 16-bit stereo AIFF of 44100 Hz as soundtest.py writes it (the samples
; start at byte 54) through ahi.device unit 0 with CMD_WRITE, in one of
; three ways:
;
;   MODE 1   the whole file as one request
;   MODE 2   requests of 8192 frames, each linked to the one before: the
;            double buffering of the AHI documentation, which is what the
;            AUDIO: handler does too
;   MODE 3   the same with 1024 frames
;
; With ahi.device 5.17 mode 1 plays every sample and mode 2 leaves out the
; first frame of each request.
;
; Build:   vasmm68k_mot -Fhunkexe -o ahiplay ahiplay.s
; No error messages: if something cannot be opened it plays nothing.
;
; Registers: a2 next sample, d4 bytes left, a3 reply port, a4/d5 the file
; in memory, a5 dos.library, d6 file handle, d7 the mode character.
        section code,code
start:  move.l  a0,a2
        clr.b   -1(a2,d0.l)
        move.b  (a2)+,d7
        addq.l  #1,a2
        move.l  #32768,chunk
        cmp.b   #'3',d7
        bne.s   .c
        move.l  #4096,chunk
.c:     move.l  4.w,a6
        lea     dosname,a1
        moveq   #37,d0
        jsr     -552(a6)
        move.l  d0,a5
        tst.l   d0
        beq     exit
        move.l  a5,a6
        move.l  a2,d1
        move.l  #1005,d2
        jsr     -30(a6)
        move.l  d0,d6
        beq     closedos
        move.l  d6,d1
        moveq   #0,d2
        moveq   #1,d3
        jsr     -66(a6)
        move.l  d6,d1
        moveq   #0,d2
        moveq   #-1,d3
        jsr     -66(a6)
        move.l  d0,d5
        move.l  4.w,a6
        move.l  d5,d0
        moveq   #0,d1
        jsr     -198(a6)
        move.l  d0,a4
        tst.l   d0
        beq     closefile
        move.l  a5,a6
        move.l  d6,d1
        move.l  a4,d2
        move.l  d5,d3
        jsr     -42(a6)
        move.l  4.w,a6
        jsr     -666(a6)
        move.l  d0,a3
        lea     req1,a1
        move.b  #5,8(a1)
        move.l  a3,14(a1)
        move.w  #80,18(a1)
        move.w  #4,48(a1)
        lea     ahiname,a0
        moveq   #0,d0
        moveq   #0,d1
        jsr     -444(a6)
        tst.l   d0
        bne     noahi
        lea     req1,a0
        lea     req2,a1
        moveq   #19,d0
.copy:  move.l  (a0)+,(a1)+
        dbra    d0,.copy
        lea     54(a4),a2
        move.l  d5,d4
        sub.l   #54,d4
        and.l   #$fffffffc,d4
        cmp.b   #'1',d7
        bne.s   chunked
        lea     req1,a1
        move.l  d4,d3
        bsr     fill
        clr.l   76(a1)
        jsr     -456(a6)
        bra     done
chunked:
        clr.l   prev
        move.l  #req1,cur
        move.l  #req2,other
.loop:  tst.l   d4
        ble.s   .finish
        move.l  chunk,d3
        cmp.l   d4,d3
        ble.s   .ok
        move.l  d4,d3
.ok:    move.l  cur,a1
        bsr     fill
        move.l  prev,76(a1)
        move.l  a1,-(sp)
        jsr     -462(a6)
        add.l   d3,a2
        sub.l   d3,d4
        move.l  prev,d0
        beq.s   .nowait
        move.l  d0,a1
        jsr     -474(a6)
.nowait:
        move.l  (sp)+,d0
        move.l  d0,prev
        move.l  other,d1
        move.l  d1,cur
        move.l  d0,other
        bra.s   .loop
.finish:
        move.l  prev,d0
        beq.s   done
        move.l  d0,a1
        jsr     -474(a6)
done:   lea     req1,a1
        jsr     -450(a6)
noahi:  move.l  a3,a0
        jsr     -672(a6)
        move.l  a4,a1
        move.l  d5,d0
        jsr     -210(a6)
closefile:
        move.l  a5,a6
        move.l  d6,d1
        jsr     -36(a6)
closedos:
        move.l  4.w,a6
        move.l  a5,a1
        jsr     -414(a6)
exit:   moveq   #0,d0
        rts

fill:   move.w  #3,28(a1)
        move.l  d3,36(a1)
        move.l  a2,40(a1)
        clr.l   44(a1)
        move.l  #3,60(a1)
        move.l  #44100,64(a1)
        move.l  #$10000,68(a1)
        move.l  #$8000,72(a1)
        rts

        section data,data
dosname: dc.b   'dos.library',0
ahiname: dc.b   'ahi.device',0
        even
chunk:  dc.l    0
prev:   dc.l    0
cur:    dc.l    0
other:  dc.l    0
req1:   dcb.b   80,0
req2:   dcb.b   80,0
