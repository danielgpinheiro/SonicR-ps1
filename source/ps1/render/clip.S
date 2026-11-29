/*
 * The world renderer's clip path in assembly (P16 round 7, plan step D1): sr_clipCell does what world.cpp's cell()
 * does (with leaf, emitPoly, edgeSplit, project, cvMid and cvClip), in the same order and with the same arithmetic,
 * so the primitives, their order in the ordering table and the counters are the C path's (WORLD_ASM=0 builds the C
 * reference; tools/ps1/world_ab.sh must say IDENTICAL, its g_srWorldTint = 2 poses send every face through here).
 *
 * Why: the C cell() keeps the face's fields, the corner pointers and the frame's limits in memory and reloads them
 * (seven cycles a main-RAM load on the timing of record). Here the face's fields and the limits live in s-registers
 * for the whole face, the corners in a0-a3 for a whole cell, and each corner word is read once where it is needed.
 *
 * Corners: world.cpp's CV (x y z u v r g b sxy oc, 40 bytes; checked there). Face: flags (byte 0), flat, clut << 16,
 * tpage << 16. Context: world.cpp's Ctx (hot_abi.h plus the offsets below, checked there).
 *
 * Registers for the whole call: s0 Ctx, s1 flags, s2 flat colour (0 = Gouraud), s3 clut << 16, s4 tpage << 16,
 * s5 affineZ, s6 fadeZ. CELL takes the corners in a0-a3, n in v1 and the depth in t9.
 */
#include "render/hot_abi.h"

#define CX_WORDS 20
#define CX_SLOWPRIMS 60
#define CX_CLIPDROP 64
#define CX_CELLS 68

#define CV_X 0
#define CV_Y 4
#define CV_Z 8
#define CV_U 12
#define CV_V 16
#define CV_R 20
#define CV_G 24
#define CV_B 28
#define CV_SXY 32
#define CV_OC 36
#define CV_SIZE 40

#define F_FLAGS 0
#define F_FLAT 4
#define F_CLUT 8
#define F_TPAGE 12

#define CLIPZ 128      /* kClipZ */
#define NEARBIT 16     /* kNear */
#define MAXDEPTH 7     /* kMaxDepth */

/* CELL's frame: 5 corners (midpoints, or the near clip's new corners), then the saved values */
#define CF_RA 200
#define CF_FP 204
#define CF_P0 208
#define CF_N 224
#define CF_DEPTH 228
#define CF_ANY 232
#define CF_XY 236
#define CF_OP 256
#define CF_SIZE 280

/* GTE: RGBC = $6, IR0 = $8, RGB2 = $22 */
#define DPCS cop2 0x0780010

    .set reorder
    .set noat
    .text

/* out = the frustum outcode of camera-space (x, y, z): near 16, left 1, right 2, top 4, bottom 8 (world.cpp frustum:
 * 256 x against -+160 z, 256 y against -+120 z, 32-bit products as the compiled C has them). Clobbers t1, t2, at. */
.macro FRUSTUM out, x, y, z
    slti \out, \z, CLIPZ
    sll \out, \out, 4
    sll $t1, \z, 7
    sll $t2, \z, 5
    addu $t1, $t1, $t2         /* 160 z */
    sll $t2, \x, 8             /* 256 x */
    subu $at, $zero, $t1
    slt $at, $t2, $at
    or \out, \out, $at
    slt $at, $t1, $t2
    sll $at, $at, 1
    or \out, \out, $at
    sll $t1, \z, 7
    sll $t2, \z, 3
    subu $t1, $t1, $t2         /* 120 z */
    sll $t2, \y, 8             /* 256 y */
    subu $at, $zero, $t1
    slt $at, $t2, $at
    sll $at, $at, 2
    or \out, \out, $at
    slt $at, $t1, $t2
    sll $at, $at, 3
    or \out, \out, $at
.endm

/* r = |r| (tmp clobbered) */
.macro ABS r, tmp
    sra \tmp, \r, 31
    xor \r, \r, \tmp
    subu \r, \r, \tmp
.endm

/* r = clamp(r, -32768, 32767) (tmp clobbered) */
.macro CLAMP16 r, tmp
    slti \tmp, \r, -32768
    beqz \tmp, 81f
    li \r, -32768
81: addiu \tmp, \r, -32768
    bltz \tmp, 82f
    li \r, 32767
82:
.endm

/* v0 = (int32)(((int64)c * q + (half << 16)) >> 16), clamped to 16 bits: one screen axis of project(). Clobbers t3,
 * t7, at, hi/lo. */
.macro AXIS c, q, half
    mult \c, \q
    mflo $v0
    mfhi $t7
    lui $at, \half
    addu $t3, $v0, $at
    sltu $at, $t3, $v0
    addu $t7, $t7, $at
    srl $t3, $t3, 16
    sll $t7, $t7, 16
    or $v0, $t3, $t7
    CLAMP16 $v0, $at
.endm

/* PROJECT: v0 = the screen position of the corner t6 (z >= CLIPZ), kept in its sxy (world.cpp project(): the
 * reciprocal 2^25 / z rounded, the products floored, clamped). Clobbers t2, t3, t7, at, hi/lo; keeps t0, t1, t4,
 * t5, t6, t8, t9, a0-a3, v1. */
PROJECT:
    lw $v0, CV_SXY($t6)
    lw $t7, CV_Z($t6)
    bnez $v0, 9f
    lui $t2, 0x0200
    divu $zero, $t2, $t7
    mflo $t2
    addiu $t2, $t2, 1
    srl $t2, $t2, 1            /* q */
    lw $t3, CV_X($t6)
    AXIS $t3, $t2, 0x00a0
    lw $t3, CV_Y($t6)
    andi $v0, $v0, 0xffff      /* px */
    mult $t3, $t2              /* the y product; q is free from here */
    move $t2, $v0
    mflo $v0
    mfhi $t7
    lui $at, 0x0078
    addu $t3, $v0, $at
    sltu $at, $t3, $v0
    addu $t7, $t7, $at
    srl $t3, $t3, 16
    sll $t7, $t7, 16
    or $v0, $t3, $t7
    CLAMP16 $v0, $at
    sll $v0, $v0, 16
    or $v0, $v0, $t2
    sw $v0, CV_SXY($t6)
9:  jr $ra

/* EDGE: v0 = 1 when the edge t4-t5 splits (world.cpp edgeSplit). Clobbers t0-t8, at, hi/lo. */
EDGE:
    move $t8, $ra
    lw $t0, CV_Z($t4)
    lw $t1, CV_Z($t5)
    slti $t2, $t0, CLIPZ
    slti $t3, $t1, CLIPZ
    or $t6, $t2, $t3
    beqz $t6, 2f
    and $t6, $t2, $t3
    move $v0, $zero
    bnez $t6, 9f               /* wholly behind the near plane */
    /* one end behind: |dx| + |dy| + |dz| > kNearSplit (256) */
    subu $t6, $t0, $t1
    ABS $t6, $t7
    lw $t2, CV_X($t4)
    lw $t3, CV_X($t5)
    subu $t2, $t2, $t3
    ABS $t2, $t7
    addu $t6, $t6, $t2
    lw $t2, CV_Y($t4)
    lw $t3, CV_Y($t5)
    subu $t2, $t2, $t3
    ABS $t2, $t7
    addu $t6, $t6, $t2
    li $t2, 256
    slt $v0, $t2, $t6
    jr $t8
2:  /* both in front: screenSplit(project(a), za, project(b), zb, affineZ) */
    move $t6, $t4
    jal PROJECT
    move $t4, $v0              /* sa */
    move $t6, $t5
    jal PROJECT                /* v0 = sb */
    sll $t2, $t4, 16
    sra $t2, $t2, 16
    sll $t3, $v0, 16
    sra $t3, $t3, 16
    subu $t2, $t2, $t3
    ABS $t2, $t7               /* dx */
    sra $t3, $t4, 16
    sra $t6, $v0, 16
    subu $t3, $t3, $t6
    ABS $t3, $t7               /* dy */
    li $v0, 1
    slti $at, $t2, 512
    beqz $at, 9f               /* dx > kEdgeMaxW */
    slti $at, $t3, 256
    beqz $at, 9f               /* dy > kEdgeMaxH */
    move $v0, $zero
    slt $at, $t0, $t1
    move $t6, $t0              /* zmin */
    subu $t7, $t1, $t0         /* zd */
    bnez $at, 3f
    move $t6, $t1
    subu $t7, $t0, $t1
3:  slt $at, $t6, $s5
    beqz $at, 9f               /* zmin >= affineZ */
    addu $t2, $t2, $t3
    slti $at, $t2, 65
    bnez $at, 9f               /* dx + dy <= kEdgeSpan */
    sll $t7, $t7, 1
    slt $v0, $t6, $t7          /* 2 zd > zmin */
9:  jr $t8

/* MID: the corner t4 = the midpoint of t5 and t6 (world.cpp cvMid). Clobbers t0-t3, t7, v0, at. */
MID:
    lw $t0, CV_X($t5)
    lw $t1, CV_X($t6)
    lw $t3, CV_Y($t5)
    addu $t0, $t0, $t1
    sra $v0, $t0, 1            /* x */
    sw $v0, CV_X($t4)
    lw $t1, CV_Y($t6)
    lw $t0, CV_Z($t5)
    addu $t3, $t3, $t1
    sra $t3, $t3, 1            /* y */
    sw $t3, CV_Y($t4)
    lw $t1, CV_Z($t6)
    nop
    addu $t0, $t0, $t1
    sra $t7, $t0, 1            /* z */
    sw $t7, CV_Z($t4)
    .irp f, CV_U, CV_V, CV_R, CV_G, CV_B
    lw $t0, \f($t5)
    lw $t1, \f($t6)
    nop
    addu $t0, $t0, $t1
    sra $t0, $t0, 1
    sw $t0, \f($t4)
    .endr
    sw $zero, CV_SXY($t4)
    FRUSTUM $t0, $v0, $t3, $t7
    sw $t0, CV_OC($t4)
    jr $ra

/* CLIP: the corner t4 = the point of t5-t6 on the near plane, t5 in front, t6 behind (world.cpp cvClip).
 * Clobbers t0-t3, t7, t8, v0, at, hi/lo. */
CLIP:
    lw $t0, CV_Z($t5)
    lw $t1, CV_Z($t6)
    li $t2, CLIPZ
    subu $t2, $t2, $t0
    sll $t2, $t2, 12
    subu $t1, $t1, $t0
    div $zero, $t2, $t1
    mflo $t8                   /* t */
    .irp f, CV_X, CV_Y, CV_U, CV_V, CV_R, CV_G, CV_B
    lw $t0, \f($t5)
    lw $t1, \f($t6)
    nop
    subu $t1, $t1, $t0
    mult $t1, $t8
    mflo $t1
    sra $t1, $t1, 12
    addu $t0, $t0, $t1
    sw $t0, \f($t4)
    .endr
    li $t7, CLIPZ
    sw $t7, CV_Z($t4)
    sw $zero, CV_SXY($t4)
    lw $v0, CV_X($t4)
    lw $t3, CV_Y($t4)
    FRUSTUM $t0, $v0, $t3, $t7
    sw $t0, CV_OC($t4)
    jr $ra

/* CORNER: t5 = the faded GPU colour, t6 = the UV, t7 = the depth of the corner t4 (world.cpp emitPoly's loop).
 * Clobbers t0-t3, at. Returns through t8. */
CORNER:
    lw $t7, CV_Z($t4)
    move $t5, $s2
    bnez $s2, 1f
    lw $t0, CV_R($t4)
    lw $t1, CV_G($t4)
    lw $t2, CV_B($t4)
    sra $t0, $t0, 4
    sra $t1, $t1, 4
    sll $t1, $t1, 8
    sra $t2, $t2, 4
    sll $t2, $t2, 16
    or $t5, $t0, $t1
    or $t5, $t5, $t2
1:  lw $t0, CV_U($t4)
    lw $t1, CV_V($t4)
    sra $t0, $t0, 4
    sra $t1, $t1, 4
    sll $t1, $t1, 8
    or $t6, $t0, $t1
    slt $at, $s6, $t7
    beqz $at, 9f               /* z <= fadeZ */
    lw $t0, CX_FOG0($s0)
    nop
    slt $at, $t0, $t7
    beqz $at, 9f               /* z <= fog0 */
    lw $t1, CX_FOGK($s0)
    subu $t0, $t7, $t0
    mult $t0, $t1
    mflo $t0
    sra $t0, $t0, 8
    slti $at, $t0, 4097
    bnez $at, 2f
    li $t0, 4096
2:  mtc2 $t5, $6
    mtc2 $t0, $8
    nop
    nop
    DPCS
    mfc2 $t5, $22
    nop
    sll $t5, $t5, 8
    srl $t5, $t5, 8
9:  jr $t8

/* LINK: link the packet at t9 (t1 words after its tag) at depth sum t0 (world.cpp link). Clobbers t0, t2, t3, at. */
.macro LINK
    lw $t2, CX_BIAS($s0)
    lw $t3, CX_OTLAST($s0)
    addu $t0, $t0, $t2
    sra $t0, $t0, 6
    bgtz $t0, 91f
    li $t0, 1
91: slt $at, $t3, $t0
    beqz $at, 92f
    move $t0, $t3
92: sll $t0, $t0, 2
    lw $t2, CX_OT($s0)
    nop
    addu $t0, $t0, $t2
    lw $t2, 0($t0)
    sll $t1, $t1, 24
    sll $t2, $t2, 8
    srl $t2, $t2, 8
    or $t2, $t2, $t1
    sw $t2, 0($t9)
    sll $t2, $t9, 8
    srl $t2, $t2, 8
    sw $t2, 0($t0)
.endm

/* EMIT: the polygon of a2 (3-5) corners a0[] (pointers), projected a1[] (world.cpp emitPoly). Clobbers everything
 * but s0-s8 and sp. */
EMIT:
    move $a3, $ra
    andi $at, $s1, 2
    bnez $at, 2f               /* no cull */
    lw $t0, 0($a1)
    lw $t1, 4($a1)
    lw $t2, 8($a1)
    /* cross(a, b, c) = (ay - by)(cx - bx) - (ax - bx)(cy - by) */
    sra $t3, $t0, 16
    sra $t4, $t1, 16
    subu $t3, $t3, $t4         /* ay - by */
    sll $t5, $t2, 16
    sra $t5, $t5, 16
    sll $t6, $t1, 16
    sra $t6, $t6, 16
    subu $t5, $t5, $t6         /* cx - bx */
    mult $t3, $t5
    mflo $t3
    sll $t5, $t0, 16
    sra $t5, $t5, 16
    subu $t5, $t5, $t6         /* ax - bx */
    sra $t7, $t2, 16
    subu $t7, $t7, $t4         /* cy - by */
    mult $t5, $t7
    mflo $t5
    subu $t3, $t3, $t5
    bgez $t3, 2f
    slti $at, $a2, 4
    bnez $at, 99f
    andi $at, $s1, 1
    beqz $at, 99f
    /* the retry: cross(a, c, d) with b = c */
    lw $t1, 12($a1)
    sra $t3, $t0, 16
    sra $t4, $t2, 16
    subu $t3, $t3, $t4         /* ay - cy */
    sll $t5, $t1, 16
    sra $t5, $t5, 16
    sll $t6, $t2, 16
    sra $t6, $t6, 16
    subu $t5, $t5, $t6         /* dx - cx */
    mult $t3, $t5
    mflo $t3
    sll $t5, $t0, 16
    sra $t5, $t5, 16
    subu $t5, $t5, $t6         /* ax - cx */
    sra $t7, $t1, 16
    subu $t7, $t7, $t4         /* dy - cy */
    mult $t5, $t7
    mflo $t5
    subu $t3, $t3, $t5
    bltz $t3, 99f
2:  lw $t0, CX_USED($s0)
    lw $t1, CX_WORDS($s0)
    addiu $t2, $t0, 26
    sltu $at, $t1, $t2
    beqz $at, 3f
    lw $t0, CX_CLIPDROP($s0)
    nop
    addiu $t0, $t0, 1
    sw $t0, CX_CLIPDROP($s0)
99: jr $a3
3:  lw $t1, CX_PRIMS($s0)
    sll $t0, $t0, 2
    addu $t9, $t1, $t0         /* q */
    /* corner 0: v1 = its colour, v0 = the depth sum */
    lw $t4, 0($a0)
    jal 50f
    lw $t0, 0($a1)
    or $at, $t6, $s3           /* uv | clut */
    sw $at, 12($t9)
    sw $t0, 8($t9)
    move $v1, $t5
    move $v0, $t7
    /* corner 1 */
    lw $t4, 4($a0)
    jal 50f
    lw $t0, 4($a1)
    sw $t5, 16($t9)
    sw $t0, 20($t9)
    or $at, $t6, $s4           /* uv | tpage */
    sw $at, 24($t9)
    addu $v0, $v0, $t7
    li $at, 3
    bne $a2, $at, 4f
    /* triangle 0, 1, 2: GP0 34h */
    lui $at, 0x3400
    or $at, $at, $v1
    sw $at, 4($t9)
    lw $t4, 8($a0)
    jal 50f
    lw $t0, 8($a1)
    sw $t5, 28($t9)
    sw $t0, 32($t9)
    sw $t6, 36($t9)
    sll $t7, $t7, 1
    addu $t0, $v0, $t7         /* z0 + z1 + 2 z2 */
    li $t1, 9
    LINK
    lw $t0, CX_USED($s0)
    lw $t1, CX_SLOWPRIMS($s0)
    addiu $t0, $t0, 10
    sw $t0, CX_USED($s0)
    addiu $t1, $t1, 1
    sw $t1, CX_SLOWPRIMS($s0)
    jr $a3
4:  /* quad, GPU order 0, 1, 3, 2: GP0 3Ch */
    lui $at, 0x3c00
    or $at, $at, $v1
    sw $at, 4($t9)
    lw $t4, 12($a0)
    jal 50f                    /* corner 3 */
    lw $t0, 12($a1)
    sw $t5, 28($t9)
    sw $t0, 32($t9)
    sw $t6, 36($t9)
    addu $v0, $v0, $t7
    move $fp, $t7              /* z3 */
    li $at, 5
    bne $a2, $at, 5f
    /* five corners: corner 3 is also the second triangle's middle corner (q + 13 words: col, xy, uv | tpage) */
    sw $t5, 68($t9)
    sw $t0, 72($t9)
    or $at, $t6, $s4
    sw $at, 76($t9)
5:  lw $t4, 8($a0)
    jal 50f                    /* corner 2 */
    lw $t0, 8($a1)
    sw $t5, 40($t9)
    sw $t0, 44($t9)
    sw $t6, 48($t9)
    addu $t0, $v0, $t7         /* z0 + z1 + z2 + z3 */
    li $t1, 12
    LINK
    lw $t0, CX_USED($s0)
    lw $t1, CX_SLOWPRIMS($s0)
    addiu $t0, $t0, 13
    sw $t0, CX_USED($s0)
    addiu $t1, $t1, 1
    sw $t1, CX_SLOWPRIMS($s0)
    li $at, 5
    bne $a2, $at, 99b
    /* the triangle 0, 3, 4 at q + 13 words: GP0 34h */
    lw $t0, 12($t9)            /* corner 0's uv | clut */
    lw $t1, 8($t9)             /* corner 0's xy */
    lui $at, 0x3400
    or $at, $at, $v1
    sw $at, 56($t9)
    sw $t1, 60($t9)
    sw $t0, 64($t9)
    lw $t0, 0($a0)
    nop
    lw $v0, CV_Z($t0)          /* z0 */
    nop
    addu $v0, $v0, $fp         /* + z3 */
    lw $t4, 16($a0)
    jal 50f                    /* corner 4 */
    lw $t0, 16($a1)
    sw $t5, 80($t9)
    sw $t0, 84($t9)
    sw $t6, 88($t9)
    sll $t7, $t7, 1
    addu $t0, $v0, $t7         /* z0 + z3 + 2 z4 */
    addiu $t9, $t9, 52
    li $t1, 9
    LINK
    lw $t0, CX_USED($s0)
    lw $t1, CX_SLOWPRIMS($s0)
    addiu $t0, $t0, 10
    sw $t0, CX_USED($s0)
    addiu $t1, $t1, 1
    sw $t1, CX_SLOWPRIMS($s0)
    jr $a3
50: move $t8, $ra
    b CORNER

/* CELL: the piece a0..a3 (n = v1 corners: 3 or 4), depth t9 (world.cpp cell). Keeps s0-s7 and sp; clobbers the rest. */
CELL:
    lw $t0, CX_CELLS($s0)
    lw $t4, CV_OC($a0)
    lw $t5, CV_OC($a1)
    addiu $t0, $t0, 1
    sw $t0, CX_CELLS($s0)
    lw $t6, CV_OC($a2)
    and $t7, $t4, $t5
    or $t8, $t4, $t5
    and $t7, $t7, $t6
    or $t8, $t8, $t6
    li $at, 4
    bne $v1, $at, 1f
    lw $t0, CV_OC($a3)
    nop
    and $t7, $t7, $t0
    or $t8, $t8, $t0
1:  beqz $t7, 2f
    jr $ra                     /* outside one plane at every corner */
2:  addiu $sp, $sp, -CF_SIZE
    sw $ra, CF_RA($sp)
    sw $fp, CF_FP($sp)
    sw $a0, CF_P0($sp)
    sw $a1, CF_P0 + 4($sp)
    sw $a2, CF_P0 + 8($sp)
    sw $a3, CF_P0 + 12($sp)
    sw $v1, CF_N($sp)
    sw $t9, CF_DEPTH($sp)
    sw $t8, CF_ANY($sp)
    move $fp, $zero
    sltiu $at, $t9, MAXDEPTH
    beqz $at, .Lleaf
    /* the edges: fp bit k = edge k splits */
    move $t4, $a0
    move $t5, $a1
    jal EDGE
    or $fp, $fp, $v0
    move $t4, $a1
    move $t5, $a2
    jal EDGE
    sll $v0, $v0, 1
    or $fp, $fp, $v0
    li $at, 4
    beq $v1, $at, 3f
    move $t4, $a2
    move $t5, $a0
    jal EDGE
    sll $v0, $v0, 2
    or $fp, $fp, $v0
    b 4f
3:  move $t4, $a2
    move $t5, $a3
    jal EDGE
    sll $v0, $v0, 2
    or $fp, $fp, $v0
    move $t4, $a3
    move $t5, $a0
    jal EDGE
    sll $v0, $v0, 3
    or $fp, $fp, $v0
4:  beqz $fp, .Lleaf
    li $at, 4
    bne $v1, $at, .Ltri
    li $at, 15
    beq $fp, $at, .Lquad4
    /* a quad with some edges split: two triangles over the diagonal 0-2, same depth */
    li $v1, 3
    jal CELL                   /* a0 a1 a2 */
    lw $a0, CF_P0($sp)
    lw $a1, CF_P0 + 8($sp)
    lw $a2, CF_P0 + 12($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL                   /* a0 a2 a3 */
    b .Lret
.Lquad4:
    /* midpoints m01 m12 m23 m30 (frame corners 0-3) and the centre m02 (corner 4) */
    move $t4, $sp
    move $t5, $a0
    move $t6, $a1
    jal MID
    addiu $t4, $sp, CV_SIZE
    lw $t5, CF_P0 + 4($sp)
    lw $t6, CF_P0 + 8($sp)
    jal MID
    addiu $t4, $sp, 2 * CV_SIZE
    lw $t5, CF_P0 + 8($sp)
    lw $t6, CF_P0 + 12($sp)
    jal MID
    addiu $t4, $sp, 3 * CV_SIZE
    lw $t5, CF_P0 + 12($sp)
    lw $t6, CF_P0($sp)
    jal MID
    addiu $t4, $sp, 4 * CV_SIZE
    move $t5, $sp
    addiu $t6, $sp, 2 * CV_SIZE
    jal MID
    lw $t9, CF_DEPTH($sp)
    nop
    addiu $t9, $t9, 1
    sw $t9, CF_DEPTH($sp)
    /* c0 = p0 m0 m4 m3 */
    lw $a0, CF_P0($sp)
    move $a1, $sp
    addiu $a2, $sp, 4 * CV_SIZE
    addiu $a3, $sp, 3 * CV_SIZE
    li $v1, 4
    jal CELL
    /* c1 = m0 p1 m1 m4 */
    move $a0, $sp
    lw $a1, CF_P0 + 4($sp)
    addiu $a2, $sp, CV_SIZE
    addiu $a3, $sp, 4 * CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 4
    jal CELL
    /* c2 = m4 m1 p2 m2 */
    addiu $a0, $sp, 4 * CV_SIZE
    addiu $a1, $sp, CV_SIZE
    lw $a2, CF_P0 + 8($sp)
    addiu $a3, $sp, 2 * CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 4
    jal CELL
    /* c3 = m3 m4 m2 p3 */
    addiu $a0, $sp, 3 * CV_SIZE
    addiu $a1, $sp, 4 * CV_SIZE
    addiu $a2, $sp, 2 * CV_SIZE
    lw $a3, CF_P0 + 12($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 4
    jal CELL
    b .Lret
.Ltri:
    addiu $t9, $t9, 1
    sw $t9, CF_DEPTH($sp)
    li $at, 7
    bne $fp, $at, .Ltri12
    /* three edges: m01 m12 m20 (frame corners 0-2), four triangles */
    move $t4, $sp
    move $t5, $a0
    move $t6, $a1
    jal MID
    addiu $t4, $sp, CV_SIZE
    lw $t5, CF_P0 + 4($sp)
    lw $t6, CF_P0 + 8($sp)
    jal MID
    addiu $t4, $sp, 2 * CV_SIZE
    lw $t5, CF_P0 + 8($sp)
    lw $t6, CF_P0($sp)
    jal MID
    /* p0 m0 m2 */
    lw $a0, CF_P0($sp)
    move $a1, $sp
    addiu $a2, $sp, 2 * CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    /* m0 p1 m1 */
    move $a0, $sp
    lw $a1, CF_P0 + 4($sp)
    addiu $a2, $sp, CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    /* m2 m1 p2 */
    addiu $a0, $sp, 2 * CV_SIZE
    addiu $a1, $sp, CV_SIZE
    lw $a2, CF_P0 + 8($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    /* m0 m1 m2 */
    move $a0, $sp
    addiu $a1, $sp, CV_SIZE
    addiu $a2, $sp, 2 * CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    b .Lret
.Ltri12:
    /* one or two edges: rotate so that the edge the rule picks is a-b (one: the split edge; two: the whole one) */
    li $at, 1
    beq $fp, $at, 5f           /* k = 0 */
    li $at, 6
    beq $fp, $at, 5f           /* two, e0 whole: k = 0 */
    li $at, 2
    beq $fp, $at, 6f           /* k = 1 */
    li $at, 5
    beq $fp, $at, 6f           /* two, e1 whole: k = 1 */
    move $t0, $a0              /* k = 2: (p2, p0, p1) */
    move $a0, $a2
    move $a2, $a1
    move $a1, $t0
    b 5f
6:  move $t0, $a0              /* k = 1: (p1, p2, p0) */
    move $a0, $a1
    move $a1, $a2
    move $a2, $t0
5:  sw $a0, CF_P0($sp)         /* a b c from here on */
    sw $a1, CF_P0 + 4($sp)
    sw $a2, CF_P0 + 8($sp)
    li $t0, 1
    beq $fp, $t0, .Lone
    li $t0, 2
    beq $fp, $t0, .Lone
    li $t0, 4
    beq $fp, $t0, .Lone
    /* two: m1 = mid(b, c) (corner 0), m2 = mid(c, a) (corner 1); (a, b, m1), (a, m1, m2), (m2, m1, c) */
    move $t4, $sp
    move $t5, $a1
    move $t6, $a2
    jal MID
    addiu $t4, $sp, CV_SIZE
    lw $t5, CF_P0 + 8($sp)
    lw $t6, CF_P0($sp)
    jal MID
    lw $a0, CF_P0($sp)
    lw $a1, CF_P0 + 4($sp)
    move $a2, $sp
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    lw $a0, CF_P0($sp)
    move $a1, $sp
    addiu $a2, $sp, CV_SIZE
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    addiu $a0, $sp, CV_SIZE
    move $a1, $sp
    lw $a2, CF_P0 + 8($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    b .Lret
.Lone:
    /* one: m = mid(a, b) (corner 0); (a, m, c), (m, b, c) */
    move $t4, $sp
    move $t5, $a0
    move $t6, $a1
    jal MID
    lw $a0, CF_P0($sp)
    move $a1, $sp
    lw $a2, CF_P0 + 8($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    move $a0, $sp
    lw $a1, CF_P0 + 4($sp)
    lw $a2, CF_P0 + 8($sp)
    lw $t9, CF_DEPTH($sp)
    li $v1, 3
    jal CELL
    b .Lret

.Lleaf:
    /* world.cpp leaf: op[] (frame) = the corners, or the near clip's corners; xy[] = their projections */
    lw $t8, CF_ANY($sp)
    nop
    andi $t8, $t8, NEARBIT
    bnez $t8, .Lnear
    sw $a0, CF_OP($sp)
    sw $a1, CF_OP + 4($sp)
    sw $a2, CF_OP + 8($sp)
    sw $a3, CF_OP + 12($sp)
    move $a2, $v1              /* m = n */
    b .Lproject
.Lnear:
    /* Sutherland-Hodgman against the near plane: for each edge a-b, a if in front, then the crossing */
    move $fp, $zero            /* m */
    move $t9, $zero            /* k */
7:  sll $t0, $t9, 2
    addu $t0, $t0, $sp
    lw $t5, CF_P0($t0)         /* a */
    addiu $t1, $t9, 1
    bne $t1, $v1, 8f
    move $t1, $zero
8:  sll $t1, $t1, 2
    addu $t1, $t1, $sp
    lw $t6, CF_P0($t1)         /* b */
    lw $t0, CV_Z($t5)
    lw $t1, CV_Z($t6)
    slti $t2, $t0, CLIPZ
    xori $t2, $t2, 1           /* ina */
    slti $t3, $t1, CLIPZ
    xori $t3, $t3, 1           /* inb */
    beqz $t2, 10f
    sll $t0, $fp, 2
    addu $t0, $t0, $sp
    sw $t5, CF_OP($t0)
    addiu $fp, $fp, 1
10: beq $t2, $t3, 11f
    bnez $t2, 12f
    move $t0, $t5              /* b in front: clip (b, a) */
    move $t5, $t6
    move $t6, $t0
12: li $t0, CV_SIZE
    multu $fp, $t0
    mflo $t4
    addu $t4, $t4, $sp         /* o[m] */
    sll $t0, $fp, 2
    addu $t0, $t0, $sp
    sw $t4, CF_OP($t0)
    addiu $fp, $fp, 1
    jal CLIP
11: addiu $t9, $t9, 1
    bne $t9, $v1, 7b
    slti $at, $fp, 3
    bnez $at, .Lret
    move $a2, $fp
.Lproject:
    /* project op[0..m-1] into xy[], with the bounding box in t0 t1 (x min max) t4 t5 (y min max) */
    move $t9, $zero
    li $t0, 0x7fffffff
    lui $t1, 0x8000
    move $t4, $t0
    move $t5, $t1
13: sll $a3, $t9, 2
    addu $a3, $a3, $sp
    lw $t6, CF_OP($a3)
    jal PROJECT
    sw $v0, CF_XY($a3)
    sll $t8, $v0, 16
    sra $t8, $t8, 16           /* x */
    slt $at, $t8, $t0
    beqz $at, 14f
    move $t0, $t8
14: slt $at, $t1, $t8
    beqz $at, 15f
    move $t1, $t8
15: sra $t8, $v0, 16           /* y */
    slt $at, $t8, $t4
    beqz $at, 16f
    move $t4, $t8
16: slt $at, $t5, $t8
    beqz $at, 17f
    move $t5, $t8
17: addiu $t9, $t9, 1
    bne $t9, $a2, 13b
    /* off the screen, or too large for the GPU (counted) */
    bltz $t1, .Lret
    bltz $t5, .Lret
    slti $at, $t0, 320
    beqz $at, .Lret
    slti $at, $t4, 240
    beqz $at, .Lret
    subu $t1, $t1, $t0
    slti $at, $t1, 1024
    beqz $at, 18f
    subu $t5, $t5, $t4
    slti $at, $t5, 512
    bnez $at, 19f
18: lw $t0, CX_CLIPDROP($s0)
    nop
    addiu $t0, $t0, 1
    sw $t0, CX_CLIPDROP($s0)
    b .Lret
19: addiu $a0, $sp, CF_OP
    addiu $a1, $sp, CF_XY
    jal EMIT
.Lret:
    lw $ra, CF_RA($sp)
    lw $fp, CF_FP($sp)
    addiu $sp, $sp, CF_SIZE
    jr $ra

/* void sr_clipCell(Ctx *x, const Face *f, CV *const *p, unsigned n): world.cpp cell(x, f, p, n, 0). */
    .globl sr_clipCell
    .type sr_clipCell, @function
sr_clipCell:
    addiu $sp, $sp, -40
    sw $ra, 32($sp)
    sw $s0, 0($sp)
    sw $s1, 4($sp)
    sw $s2, 8($sp)
    sw $s3, 12($sp)
    sw $s4, 16($sp)
    sw $s5, 20($sp)
    sw $s6, 24($sp)
    move $s0, $a0
    lbu $s1, F_FLAGS($a1)
    lw $s2, F_FLAT($a1)
    lw $s3, F_CLUT($a1)
    lw $s4, F_TPAGE($a1)
    lw $s5, CX_AFFINEZ($s0)
    lw $s6, CX_FADEZ($s0)
    move $v1, $a3
    lw $a0, 0($a2)
    lw $a1, 4($a2)
    lw $a3, 12($a2)
    lw $a2, 8($a2)
    move $t9, $zero
    jal CELL
    lw $ra, 32($sp)
    lw $s0, 0($sp)
    lw $s1, 4($sp)
    lw $s2, 8($sp)
    lw $s3, 12($sp)
    lw $s4, 16($sp)
    lw $s5, 20($sp)
    lw $s6, 24($sp)
    addiu $sp, $sp, 40
    jr $ra
    .size sr_clipCell, . - sr_clipCell
