# _start for the test programs: main's result is the exit code.
	.text
	.globl _start
_start:
	stwu 1,-32(1)
	bl main
	li 0,1
	sc
	b .
