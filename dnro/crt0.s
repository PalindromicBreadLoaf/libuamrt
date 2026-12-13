.section .crt0, "ax"
.global _start
.type _start, %function
_start:
	b _start
	.word __nx_mod0 - _start
	.space 8, 0
	.org 0xf0

.global __nx_mod0
.type __nx_mod0, %object
__nx_mod0:
	.ascii "MOD0"
	.word _DYNAMIC - __nx_mod0
	.word 0
	.word 0
	.word 0
	.word 0
	.word 0
.size __nx_mod0, . - __nx_mod0
