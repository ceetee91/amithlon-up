# selfmod's code buffer: writable and executable, for qemu-powerpc as well
	.section .wtext,"awx",@progbits
	.globl code
	.p2align 5
code:
	.space 256
