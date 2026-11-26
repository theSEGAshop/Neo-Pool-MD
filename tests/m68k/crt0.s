| crt0.s - entry for the run68k test image: vectors, stack, args from 0xF00000, exit through the port.
    .section .vectors,"ax"
    .long   0x00EFFFF0          | initial SSP
    .long   _start              | initial PC
    .text
    .globl  _start
_start:
    move.l  #0xF00004,-(%sp)    | argv
    move.l  0xF00000,-(%sp)     | argc
    jsr     main
    move.l  %d0,0xFFFFF4        | exit(code)
1:  bra.s   1b
