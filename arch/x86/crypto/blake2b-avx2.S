#include <linux/linkage.h>

.section .rodata
.align 64
SIGMA_DATA:
.byte 0,8,16,24,32,40,48,56,64,72,80,88,96,104,112,120
.byte 112,80,32,64,72,120,104,48,8,96,0,16,88,56,40,24
.byte 88,64,96,0,40,16,120,104,80,112,24,48,56,8,72,32
.byte 56,72,24,8,104,96,88,112,16,48,40,80,32,0,120,64
.byte 72,0,40,56,16,32,80,120,112,8,88,96,48,64,24,104
.byte 16,96,48,80,0,88,64,24,32,104,56,40,120,112,8,72
.byte 96,40,8,120,112,104,32,80,0,56,48,24,72,16,64,88
.byte 104,88,56,112,96,8,24,72,40,0,120,32,64,48,16,80
.byte 48,120,112,72,88,24,0,64,96,16,104,56,8,32,80,40
.byte 80,16,64,32,56,48,8,40,120,88,72,112,24,96,104,0
.byte 0,8,16,24,32,40,48,56,64,72,80,88,96,104,112,120
.byte 112,80,32,64,72,120,104,48,8,96,0,16,88,56,40,24

.align 32
BLAKE2B_IV:
.quad 0x6a09e667f3bcc908
.quad 0xbb67ae8584caa73b
.quad 0x3c6ef372fe94f82b
.quad 0xa54ff53a5f1d36f1
.quad 0x510e527fade682d1
.quad 0x9b05688c2b3e6c1f
.quad 0x1f83d9abfb41bd6b
.quad 0x5be0cd19137e2179

.align 16
ROTATE16_DATA:
.byte 2,3,4,5,6,7,0,1,10,11,12,13,14,15,8,9 /* 64 bit rotate right by 16 */
ROTATE24_DATA:
.byte 3,4,5,6,7,0,1,2,11,12,13,14,15,8,9,10 /* 64 bit rotate right by 24 */

STATE = %rdi
BUFFER = %rsi
NBLOCKS = %rdx
STRIDE = %rcx

T0 = %r9
T1 = %r8

F = %xmm7
FT = %ymm11
FT_LO = %xmm11
FT_LO_TMP = %xmm5

IV_LO = %ymm10
IV_HI = %ymm9

H_LO = %ymm1
H_HI = %ymm0

V_A = %ymm3
V_B = %ymm2
V_C = %ymm5
V_D = %ymm4

SIGMA_LINE = %rax
SIGMA_END = %r10

ROTATE16 = %ymm8
ROTATE24 = %ymm7

.macro LOAD_MESSAGE q1, q2, q3, q4
	movzbq \q1(SIGMA_LINE), %r11
	movzbq \q2(SIGMA_LINE), %r12
	movzbq \q3(SIGMA_LINE), %r13
	movzbq \q4(SIGMA_LINE), %r14

	vmovq (BUFFER,%r11), %xmm13
	vpinsrq $1, (BUFFER,%r12), %xmm13, %xmm13
	vmovq (BUFFER,%r13), %xmm6
	vpinsrq $1, (BUFFER,%r14), %xmm6, %xmm6
	vinserti128 $0x1, %xmm6, %ymm13, %ymm13
.endm

.macro G1

	// Va = Va + Vb + x
	vpaddq %ymm13, V_A, V_A
	vpaddq V_B, V_A, V_A

	// Vd = (Vd xor Va) rotateright 32
	vpxor V_A, V_D, V_D
	vpshufd $177, V_D, V_D

	// Vc = Vc + Vd
	vpaddq V_D, V_C, V_C

	// Vb = (Vb xor Vc) rotateright 24
	vpxor V_C, V_B, V_B
	vpshufb ROTATE24, V_B, V_B
.endm

.macro G2
	// Va = Va + Vb + y
	vpaddq %ymm13, V_A, V_A
	vpaddq V_B, V_A, V_A

	// Vd = (Vd xor Va) rotateright 16
	vpxor V_A, V_D, V_D
	vpshufb ROTATE16, V_D, V_D

	// Vc = Vc + Vd
	vpaddq V_D, V_C, V_C

	// Vb = (Vb xor Vc) rotateright 63
	vpxor V_B, V_C, V_B
	vpsrlq $63, V_B, %ymm6
	vpsllq $1, V_B, V_B
	vpor %ymm6, V_B, V_B
.endm

.text
SYM_FUNC_START(blake2b_compress_avx2)
.align 64

	pushq %r10
	pushq %r11
	pushq %r12
	pushq %r13
	pushq %r14

	movq 64(STATE), T0
	movq 72(STATE), T1

	vmovdqu (STATE), H_LO
	vmovdqu 32(STATE), H_HI

	vmovq -80(STATE), F
	vpinsrq $1, 88(STATE), F, F

	leaq BLAKE2B_IV(%rip), %r12
	vmovdqu (%r12), IV_LO
	vmovdqu 32(%r12), IV_HI

	leaq ROTATE16_DATA(%rip), %r12
	vbroadcasti128 (%r12), ROTATE16

	leaq ROTATE24_DATA(%rip), %r12
	vbroadcasti128 (%r12), ROTATE24

.block_compress:
	addq STRIDE, T0
	vmovq T0, FT_LO
	adcq $0, T1
	vpinsrq $1, T1, FT_LO, FT_LO
	vinserti128 $1, F, FT, FT

	vmovdqa H_LO, V_A
	vmovdqa H_HI, V_B
	vmovdqa IV_LO, V_C
	vpxor IV_HI, FT, V_D

	leaq SIGMA_DATA(%rip), SIGMA_LINE
	leaq SIGMA_DATA+0xc0(%rip), SIGMA_END
	jmp .compress_round

.align 64
.compress_round:
	LOAD_MESSAGE 0, 2, 4, 6

	G1

	LOAD_MESSAGE 1, 3, 5, 7

	G2

	// Diagonalize
	vpermq $57, V_B, V_B
	vpermq $78, V_C, V_C
	vpermq $147, V_D, V_D

	LOAD_MESSAGE 8, 10, 12, 14

	G1

	LOAD_MESSAGE 9, 11, 13, 15

	G2

	// Undiagonilize
	vpermq $147, V_B, V_B
	vpermq $78, V_C, V_C
	vpermq $57, V_D, V_D


	addq $16, SIGMA_LINE
	cmpq SIGMA_END, SIGMA_LINE
	jb .compress_round

	vpxor V_C, V_A, V_A
	vpxor V_D, V_B, V_B
	vpxor H_LO, V_A, H_LO
	vpxor H_HI, V_B, H_HI

	testq NBLOCKS, NBLOCKS
	je .compress_done

	addq STRIDE, BUFFER
	addq $-1, NBLOCKS
	jmp .block_compress
.compress_done:
	vmovdqu H_LO, (STATE)
	vmovdqu H_HI, 32(STATE)
	movq T0, 64(STATE)
	movq T1, 72(STATE)

	popq %r14
	popq %r13
	popq %r12
	popq %r11
	popq %r10

	RET
SYM_FUNC_END(blake2b_compress_avx2)
