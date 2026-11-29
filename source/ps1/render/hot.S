/*
 * The world renderer's hot face loops in assembly (P05b WP1): sr_stripFaces, sr_decoFaces, sr_gridTiles.
 *
 * The same decisions, in the same order, as the C loops in world.cpp (stripFaces, decoFaces, gridTiles; built
 * with WORLD_ASM=0 they are the reference, and the per-pose counters of both builds must be identical):
 * far / fog-end skip, near the eye or band -> faceOut (the general face, C), back face on the GTE (NCLIP), off
 * the screen, too wide for the GPU or an edge the perspective rule splits -> faceOut, else one GP0 packet linked into the ordering table, faded on the GTE (DPCS) in
 * the fade band.
 *
 * Why assembly: the timing of record (DuckStation's recompiler) charges one cycle an instruction and seven a
 * main-RAM load; the scratchpad (the frame context, SXY / SZ) is cheap. Here every value lives in a register for
 * the whole face, nothing goes to the stack, the face record is read with the fewest RAM loads, load and branch
 * delay slots do work.
 *
 * Context: a0 = Ctx * (on the scratchpad, field offsets in hot_abi.h); s0 holds it in every loop and .Lfade
 * reads fog0 / fogK through it. Counters are added in the context (scratchpad words).
 */
#include "render/hot_abi.h"

    .set noreorder
    .set noat
    .text

/* GTE: SXY0-2 = $12-$14, MAC0 = $24, RGBC = $6, IR0 = $8, RGB2 = $22 */
#define NCLIP cop2 0x01400006
#define DPCS cop2 0x0780010

/* dst = the GPU colour of a 15-bit colour (r | g << 5 | b << 10): 5 bits per channel, << 3 (128 = 1.0, up to 248;
 * P09: the pack's colours after sr_courseTint) */
.macro CONV dst, src, tmp
    andi \dst, \src, 0x1f
    sll \dst, \dst, 3
    andi \tmp, \src, 0x3e0
    sll \tmp, \tmp, 6
    or \dst, \dst, \tmp
    andi \tmp, \src, 0x7c00
    sll \tmp, \tmp, 9
    or \dst, \dst, \tmp
.endm

/* ctx counter += 1 */
.macro COUNT off
    lw $at, \off($s0)
    nop
    addiu $at, $at, 1
    sw $at, \off($s0)
.endm

/* Screen tests of the corners a0..a3 (SXY words): every corner left of / above / right of / below the screen ->
 * \off; a corner farther from a0 than x -255..256 or y -127..128 -> \wide. Clobbers t0-t7, at. */
.macro SCREEN off, wide
    and $t0, $a0, $a1
    and $t0, $t0, $a2
    and $t0, $t0, $a3
    lui $t1, 0x8000
    ori $t1, $t1, 0x8000
    and $t0, $t0, $t1          /* sign of every x (bit 15) or every y (bit 31) */
    bnez $t0, \off
    lui $t1, 0x0140            /* 320 << 16 */
    sll $t4, $a0, 16
    sll $t5, $a1, 16
    sll $t6, $a2, 16
    sll $t7, $a3, 16
    subu $t0, $t4, $t1
    subu $t2, $t5, $t1
    or $t0, $t0, $t2
    subu $t2, $t6, $t1
    or $t0, $t0, $t2
    subu $t2, $t7, $t1
    or $t0, $t0, $t2           /* negative unless every x >= 320 */
    lui $t1, 0x00f0            /* 240 << 16: the low half (x) never borrows */
    subu $t2, $a0, $t1
    subu $t3, $a1, $t1
    or $t2, $t2, $t3
    subu $t3, $a2, $t1
    or $t2, $t2, $t3
    subu $t3, $a3, $t1
    or $t2, $t2, $t3           /* negative unless every y >= 240 */
    and $t0, $t0, $t2
    bgez $t0, \off
    lui $t1, 0x00ff            /* delay: 255 << 16 */
    subu $t5, $t5, $t4
    addu $t5, $t5, $t1
    subu $t6, $t6, $t4
    addu $t6, $t6, $t1
    or $t5, $t5, $t6
    subu $t7, $t7, $t4
    addu $t7, $t7, $t1
    or $t5, $t5, $t7           /* (x - ax + 255) << 16, ORed: bits 16-24 when every one is 0..511 */
    sra $t4, $a0, 16
    sra $t0, $a1, 16
    subu $t0, $t0, $t4
    addiu $t0, $t0, 127
    or $t5, $t5, $t0
    sra $t0, $a2, 16
    subu $t0, $t0, $t4
    addiu $t0, $t0, 127
    or $t5, $t5, $t0
    sra $t0, $a3, 16
    subu $t0, $t0, $t4
    addiu $t0, $t0, 127
    or $t5, $t5, $t0           /* y - ay + 127, ORed: bits 0-7 when every one is 0..255 (|y| < 1024) */
    lui $t1, 0xfe00
    ori $t1, $t1, 0xff00
    and $t5, $t5, $t1
    bnez $t5, \wide
    nop
.endm

/* The perspective half of the clip path's edge rule (world.cpp screenSplit), for a face that passed SCREEN (so no
 * edge is wider than the GPU allows) and whose nearest corner is nearer than affineZ (t9): edge a-b splits when its
 * nearer end is nearer than affineZ, |dx| + |dy| > kEdgeSpan (64) and 2 |za - zb| > that end's depth -> \out.
 * SXY in \pa / \pb, SZ in \za / \zb. Clobbers t4-t7, at. */
.macro EDGE pa, pb, za, zb, out
    slt $at, \za, \zb
    beqz $at, 91f
    move $t7, \zb
    move $t7, \za             /* t7 = the nearer end's depth */
91: slt $at, $t7, $t9
    beqz $at, 92f
    subu $t6, \za, \zb
    sra $t5, $t6, 31
    xor $t6, $t6, $t5
    subu $t6, $t6, $t5
    sll $t6, $t6, 1            /* 2 |za - zb| */
    slt $at, $t7, $t6
    beqz $at, 92f
    sll $t4, \pa, 16
    sll $t5, \pb, 16
    subu $t4, $t4, $t5
    sra $t4, $t4, 16           /* dx (|dx| <= 511 after SCREEN) */
    sra $t5, $t4, 31
    xor $t4, $t4, $t5
    subu $t4, $t4, $t5
    sra $t5, \pa, 16
    sra $t6, \pb, 16
    subu $t5, $t5, $t6
    sra $t6, $t5, 31
    xor $t5, $t5, $t6
    subu $t5, $t5, $t6
    addu $t4, $t4, $t5
    slti $at, $t4, 65
    beqz $at, \out
    nop
92:
.endm

/* The four edges of slots 0..3 (a0..a3, SZ t0..t3; a triangle's slot 3 = slot 2: a zero edge never splits) */
.macro EDGES out
    EDGE $a0, $a1, $t0, $t1, \out
    EDGE $a1, $a2, $t1, $t2, \out
    EDGE $a2, $a3, $t2, $t3, \out
    EDGE $a3, $a0, $t3, $t0, \out
.endm

/* t0 = &ot[bucket]: bucket = (sum + bias) >> 6 clamped to 1..otLast. Clobbers t2, at. */
.macro BUCKET sum
    lw $t0, CX_BIAS($s0)
    lw $t2, CX_OTLAST($s0)
    addu $t0, \sum, $t0
    sra $t0, $t0, 6
    bgtz $t0, 91f
    slt $at, $t2, $t0
    li $t0, 1
91: beqz $at, 92f
    sll $t0, $t0, 2
    sll $t0, $t2, 2
92: lw $t2, CX_OT($s0)
    nop
    addu $t0, $t0, $t2
.endm

/* link the packet at s4 (`words` words after its tag) into the bucket at t0, then advance s4. Clobbers t2, t3. */
.macro LINK words
    lw $t2, 0($t0)
    lui $t3, (\words << 8)
    or $t2, $t2, $t3
    sw $t2, 0($s4)
    sll $t3, $s4, 8
    srl $t3, $t3, 8
    sw $t3, 0($t0)
    addiu $s4, $s4, 4 * (\words + 1)
.endm

/* t5 = the colour t5 faded towards the horizon tone at depth t6 (the GTE's DPCS; FC is set per frame). The
 * command byte of t5 passes through (RGB2's code = RGBC's). Clobbers t6, t7, at. */
    .align 2
.Lfade:
    lw $t7, CX_FOG0($s0)
    nop
    slt $at, $t7, $t6
    beqz $at, 1f
    subu $t6, $t6, $t7
    lw $t7, CX_FOGK($s0)
    nop
    mult $t6, $t7
    mtc2 $t5, $6
    mflo $t6
    sra $t6, $t6, 8
    slti $at, $t6, 4097
    bnez $at, 2f
    nop
    li $t6, 4096
2:  mtc2 $t6, $8
    nop
    nop
    DPCS
    mfc2 $t5, $22
1:  jr $ra
    nop

/* frame: 16 bytes of argument home + 3 stack arguments of sr_faceOut, then s0-s8 and ra */
#define FRAME 72
.macro PROLOGUE
    addiu $sp, $sp, -FRAME
    sw $ra, 68($sp)
    sw $s8, 64($sp)
    sw $s7, 60($sp)
    sw $s6, 56($sp)
    sw $s5, 52($sp)
    sw $s4, 48($sp)
    sw $s3, 44($sp)
    sw $s2, 40($sp)
    sw $s1, 36($sp)
    sw $s0, 32($sp)
.endm
.macro EPILOGUE
    lw $ra, 68($sp)
    lw $s8, 64($sp)
    lw $s7, 60($sp)
    lw $s6, 56($sp)
    lw $s5, 52($sp)
    lw $s4, 48($sp)
    lw $s3, 44($sp)
    lw $s2, 40($sp)
    lw $s1, 36($sp)
    lw $s0, 32($sp)
    jr $ra
    addiu $sp, $sp, FRAME
.endm

/* s4 = prims + used */
.macro LOADQ
    lw $t0, CX_PRIMS($s0)
    lw $t1, CX_USED($s0)
    nop
    sll $t1, $t1, 2
    addu $s4, $t0, $t1
.endm
/* used = s4 - prims */
.macro STOREQ
    lw $t0, CX_PRIMS($s0)
    nop
    subu $t0, $s4, $t0
    srl $t0, $t0, 2
    sw $t0, CX_USED($s0)
.endm

/* ---------------------------------------------------------------------------------------------------------- */
/* void sr_stripFaces(Ctx *x, const SrStripFace *sf, unsigned n, const SrTexRef *tref)
 * Track faces: face f uses vertices 2f, 2f+1, 2f+3, 2f+2 as slots 0..3 (GPU order = vertices 2f..2f+3).
 * s1 sf, s2 end, s3 tref, s4 q, s5 &xy[2f], s6 &z[2f], s7 &verts[2f], s8 unused */
    .global sr_stripFaces
    .type sr_stripFaces, @function
    .align 2
sr_stripFaces:
    PROLOGUE
    move $s0, $a0
    move $s1, $a1
    sll $t0, $a2, 1
    addu $t0, $t0, $a2
    sll $t0, $t0, 1
    addu $s2, $a1, $t0
    move $s3, $a3
    LOADQ
    lw $s5, CX_XY($s0)
    lw $s6, CX_Z($s0)
    lw $s7, CX_VERTS($s0)
    beq $s1, $s2, .Ls_done
    nop
.Ls_loop:
    lw $t0, 0($s6)             /* SZ of slots 0, 1, 2 (vertex 2f+3), 3 (2f+2) */
    lw $t1, 4($s6)
    lw $t2, 12($s6)
    lw $t3, 8($s6)
    move $v0, $t0              /* v0 = min, v1 = max of slots 0, 1 */
    slt $at, $t1, $t0
    beqz $at, 1f
    move $v1, $t1
    move $v0, $t1
    move $v1, $t0
1:  move $a0, $t2              /* a0 = min, a1 = max of slots 2, 3 */
    slt $at, $t3, $t2
    beqz $at, 2f
    move $a1, $t3
    move $a0, $t3
    move $a1, $t2
2:  slt $at, $a0, $v0
    beqz $at, 3f
    slt $t4, $v1, $a1
    move $v0, $a0
3:  beqz $t4, 4f
    lw $t5, CX_FAR4($s0)
    move $v1, $a1
4:  lw $t6, CX_FOG1($s0)
    slt $at, $t5, $v1          /* a vertex past the far distance */
    bnez $at, .Ls_far
    slt $t7, $t6, $v0          /* every vertex past the fog end */
    bnez $t7, .Ls_far
    lw $t6, CX_OUTZ($s0)
    slti $at, $v0, HOT_NEARSZ  /* a vertex nearer than the near limit: general path (the clip path) */
    bnez $at, .Ls_out
    slt $t7, $t6, $v1          /* in the band (variant 3): general path */
    bnez $t7, .Ls_out
    lbu $t8, 2($s1)            /* flags */
    lw $a0, 0($s5)             /* SXY: a0 slot 0, a1 slot 1, a2 slot 2 (vertex 2f+3), a3 slot 3 (2f+2) */
    lw $a1, 4($s5)
    andi $at, $t8, 2           /* no culling */
    lw $a2, 12($s5)
    bnez $at, .Ls_front
    lw $a3, 8($s5)
    mtc2 $a0, $12
    mtc2 $a1, $13
    mtc2 $a2, $14
    andi $t9, $t8, 1
    nop
    NCLIP
    mfc2 $at, $24
    nop
    bgez $at, .Ls_front
    nop
    beqz $t9, .Ls_back         /* no retry on (slots 0, 2, 3) */
    nop
    mtc2 $a0, $12
    mtc2 $a2, $13
    mtc2 $a3, $14
    nop
    nop
    NCLIP
    mfc2 $at, $24
    nop
    bltz $at, .Ls_back
    nop
.Ls_front:
    SCREEN .Ls_next, .Ls_out
    lw $t9, CX_AFFINEZ($s0)
    nop
    slt $at, $v0, $t9          /* nearer than the perspective limit: the edge rule (P05c) */
    beqz $at, 95f
    lw $t0, 0($s6)
    lw $t1, 4($s6)
    lw $t2, 12($s6)
    lw $t3, 8($s6)
    EDGES .Ls_out
95:
    lhu $t0, 0($s1)            /* texture reference */
    lw $t4, 0($s6)
    lw $t5, 4($s6)
    sll $t1, $t0, 1
    addu $t1, $t1, $t0
    sll $t1, $t1, 2
    addu $t1, $t1, $s3         /* t1 = &tref[i] */
    lw $t6, 8($s6)
    lw $t7, 12($s6)
    addu $t4, $t4, $t5
    addu $t4, $t4, $t6
    addu $t9, $t4, $t7         /* t9 = sum of the four SZ */
    BUCKET $t9
    lw $t3, 0($t1)             /* texture words */
    lw $t4, 4($t1)
    lw $t5, 8($t1)
    lw $t2, CX_FADEZ($s0)
    sw $t3, 12($s4)            /* both packets: word 3 = uv0 | CLUT */
    slt $t2, $t2, $v1          /* t2 = faded */
    andi $at, $t8, 0x80
    bnez $at, .Ls_flat
    lw $t3, CX_FLATZ($s0)
    nop
    slt $at, $t3, $v0
    bnez $at, .Ls_flat
    nop
    /* Gouraud quad 3Ch: colour, xy, uv for vertices 2f, 2f+1, 2f+2, 2f+3 */
    sw $t4, 24($s4)
    srl $t3, $t5, 16
    sw $t3, 36($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 48($s4)
    sw $a0, 8($s4)
    sw $a1, 20($s4)
    sw $a3, 32($s4)
    sw $a2, 44($s4)
    bnez $t2, .Ls_gfade
    lhu $a0, 6($s7)            /* colours of vertices 2f..2f+3 */
    lhu $a1, 14($s7)
    lhu $a2, 22($s7)
    lhu $a3, 30($s7)
    CONV $t5, $a0, $at
    lui $at, 0x3c00
    or $t5, $t5, $at
    sw $t5, 4($s4)
    CONV $t5, $a1, $at
    sw $t5, 16($s4)
    CONV $t5, $a2, $at
    sw $t5, 28($s4)
    CONV $t5, $a3, $at
    b .Ls_glink
    sw $t5, 40($s4)
.Ls_gfade:
    COUNT CX_FOGGED
    lhu $a0, 6($s7)
    lhu $a1, 14($s7)
    lhu $a2, 22($s7)
    lhu $a3, 30($s7)
    CONV $t5, $a0, $at
    lui $at, 0x3c00
    or $t5, $t5, $at
    jal .Lfade
    lw $t6, 0($s6)
    sw $t5, 4($s4)
    CONV $t5, $a1, $at
    jal .Lfade
    lw $t6, 4($s6)
    sw $t5, 16($s4)
    CONV $t5, $a2, $at
    jal .Lfade
    lw $t6, 8($s6)
    sw $t5, 28($s4)
    CONV $t5, $a3, $at
    jal .Lfade
    lw $t6, 12($s6)
    sw $t5, 40($s4)
.Ls_glink:
    LINK 12
    COUNT CX_FACES
.Ls_next:
    addiu $s1, $s1, 6
    addiu $s5, $s5, 8
    addiu $s6, $s6, 8
    bne $s1, $s2, .Ls_loop
    addiu $s7, $s7, 16
.Ls_done:
    STOREQ
    EPILOGUE

.Ls_far:
    COUNT CX_FAR
    b .Ls_next
    nop
.Ls_back:
    COUNT CX_BACK
    b .Ls_next
    nop

    /* flat-textured quad 2Ch: the face's flat colour (bit 7) or vertex 2f's, faded at the mean depth */
.Ls_flat:
    sw $a0, 8($s4)
    sw $t4, 20($s4)
    sw $a1, 16($s4)
    srl $t3, $t5, 16
    sw $t3, 28($s4)
    sw $a3, 24($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 36($s4)
    sw $a2, 32($s4)
    andi $at, $t8, 0x80
    beqz $at, 1f
    lhu $a0, 6($s7)
    lhu $a0, 4($s1)
1:  nop
    CONV $t5, $a0, $at
    lui $at, 0x2c00
    beqz $t2, 2f
    or $t5, $t5, $at
    COUNT CX_FOGGED
    jal .Lfade
    sra $t6, $t9, 2
2:  sw $t5, 4($s4)
    LINK 9
    COUNT CX_FACES
    COUNT CX_FLAT
    b .Ls_next
    nop

    /* the general face (C): sr_faceOut(x, quad, b | (b+1) << 16, (b+3) | (b+2) << 16, flat colour, flags, tref) */
.Ls_out:
    STOREQ
    lw $t0, CX_XY($s0)
    lbu $t8, 2($s1)
    subu $t0, $s5, $t0
    srl $t0, $t0, 2            /* b */
    addiu $t1, $t0, 1
    sll $t1, $t1, 16
    or $a2, $t0, $t1
    addiu $t1, $t0, 2
    sll $t1, $t1, 16
    addiu $t0, $t0, 3
    or $a3, $t0, $t1
    sw $t8, 20($sp)
    lhu $t0, 0($s1)
    andi $at, $t8, 0x80
    sll $t1, $t0, 1
    addu $t1, $t1, $t0
    sll $t1, $t1, 2
    addu $t1, $t1, $s3
    sw $t1, 24($sp)
    beqz $at, 1f
    move $t5, $zero
    lhu $t1, 4($s1)
    nop
    CONV $t5, $t1, $at
1:  sw $t5, 16($sp)
    move $a0, $s0
    jal sr_faceOut
    li $a1, 1
    LOADQ
    b .Ls_next
    nop
    .size sr_stripFaces, . - sr_stripFaces

/* ---------------------------------------------------------------------------------------------------------- */
/* Min / max of four depths t0..t3 -> v0 (min), v1 (max), then the far / fog-end skip (-> \far) and the general
 * path (-> \out): a vertex nearer than the perspective split, or one in the band (variant 3). \mn0 and \mx0 are
 * scratch (\mx0 may be t7). Clobbers t4-t7, at. */
.macro ZTESTS far, out, mn0, mx0
    move $v0, $t0
    slt $at, $t1, $t0
    beqz $at, 81f
    move $v1, $t1
    move $v0, $t1
    move $v1, $t0
81: move \mn0, $t2
    slt $at, $t3, $t2
    beqz $at, 82f
    move \mx0, $t3
    move \mn0, $t3
    move \mx0, $t2
82: slt $at, \mn0, $v0
    beqz $at, 83f
    slt $t4, $v1, \mx0
    move $v0, \mn0
83: beqz $t4, 84f
    lw $t5, CX_FAR4($s0)
    move $v1, \mx0
84: lw $t6, CX_FOG1($s0)
    slt $at, $t5, $v1
    bnez $at, \far
    slt $t7, $t6, $v0
    bnez $t7, \far
    lw $t6, CX_OUTZ($s0)
    slti $at, $v0, HOT_NEARSZ
    bnez $at, \out
    slt $t7, $t6, $v1
    bnez $t7, \out
    nop
.endm

/* t5 = the GPU colour of the vertex at byte offset \off (x 4 of its index) of the current object, | \cmd << 24.
 * Clobbers \off, at. */
.macro VCOL off, cmd
    sll \off, \off, 1
    addu \off, \off, $s7
    lhu \off, 6(\off)
    nop
    CONV $t5, \off, $at
.if \cmd
    lui $at, (\cmd << 8)
    or $t5, $t5, $at
.endif
.endm

/* t6 = SZ of the vertex at byte offset ctx.tmp[\k] (for .Lfade, in its delay slot's load) */
.macro TMPZ k
    lw $t6, CX_TMP + 4 * \k($s0)
    nop
    addu $t6, $t6, $s6
.endm

/* void sr_decoFaces(Ctx *x, const SrDecoFace *df, unsigned n, const SrTexRef *tref)
 * Decoration faces: 9-bit vertex indices, quads (flags bit 7) and triangles (slot 3 = slot 2).
 * s1 df, s2 end, s3 tref, s4 q, s5 xy, s6 z, s7 verts (bases), s8 the face's depth sum; ctx.tmp = the four
 * corners' byte offsets (index x 4) */
    .global sr_decoFaces
    .type sr_decoFaces, @function
    .align 2
sr_decoFaces:
    PROLOGUE
    move $s0, $a0
    move $s1, $a1
    sll $t0, $a2, 3
    addu $s2, $a1, $t0
    move $s3, $a3
    LOADQ
    lw $s5, CX_XY($s0)
    lw $s6, CX_Z($s0)
    lw $s7, CX_VERTS($s0)
    beq $s1, $s2, .Ld_done
    nop
.Ld_loop:
    lw $t9, 0($s1)             /* i0 | i1 << 8 | i2 << 16 | i3 << 24 */
    lw $t8, 4($s1)             /* tref | flags << 16 | hi << 24 */
    nop
    srl $t0, $t8, 24           /* hi: bit 8 of each index */
    bnez $t0, .Ld_hi
    sll $a0, $t9, 2            /* delay */
    /* D63: no index past 255 (most faces): the byte offsets (index x 4) straight from the packed word */
    andi $a0, $a0, 0x3fc
    srl $a1, $t9, 6
    andi $a1, $a1, 0x3fc
    srl $a2, $t9, 14
    andi $a2, $a2, 0x3fc
    sll $at, $t8, 8            /* quad (flags bit 7) -> sign */
    bgez $at, 2f
    move $a3, $a2              /* triangle: slot 3 = slot 2 */
    srl $a3, $t9, 22
    b 2f
    andi $a3, $a3, 0x3fc
.Ld_hi:
    andi $a0, $t9, 0xff
    andi $at, $t0, 1
    sll $at, $at, 8
    or $a0, $a0, $at
    srl $a1, $t9, 8
    andi $a1, $a1, 0xff
    andi $at, $t0, 2
    sll $at, $at, 7
    or $a1, $a1, $at
    srl $a2, $t9, 16
    andi $a2, $a2, 0xff
    andi $at, $t0, 4
    sll $at, $at, 6
    or $a2, $a2, $at
    sll $at, $t8, 8            /* quad (flags bit 7) -> sign */
    bgez $at, 1f
    move $a3, $a2              /* triangle: slot 3 = slot 2 */
    srl $a3, $t9, 24
    andi $at, $t0, 8
    sll $at, $at, 5
    or $a3, $a3, $at
1:  sll $a0, $a0, 2
    sll $a1, $a1, 2
    sll $a2, $a2, 2
    sll $a3, $a3, 2
2:  sw $a0, CX_TMP($s0)
    sw $a1, CX_TMP + 4($s0)
    sw $a2, CX_TMP + 8($s0)
    sw $a3, CX_TMP + 12($s0)
    addu $t0, $s6, $a0
    lw $t0, 0($t0)
    addu $t1, $s6, $a1
    lw $t1, 0($t1)
    addu $t2, $s6, $a2
    lw $t2, 0($t2)
    addu $t3, $s6, $a3
    lw $t3, 0($t3)
    addu $s8, $t0, $t1
    addu $s8, $s8, $t2
    addu $s8, $s8, $t3         /* depth sum (a triangle counts slot 2 twice) */
    ZTESTS .Ld_far, .Ld_out, $t9, $t7
    addu $t4, $s5, $a0         /* SXY of slots 0..3 (offsets stay in ctx.tmp) */
    lw $a0, 0($t4)
    addu $t5, $s5, $a1
    lw $a1, 0($t5)
    addu $t6, $s5, $a2
    lw $a2, 0($t6)
    addu $t7, $s5, $a3
    lw $a3, 0($t7)
    srl $at, $t8, 16
    andi $at, $at, 2           /* no culling */
    bnez $at, .Ld_front
    sll $t9, $t8, 8            /* delay: quad -> sign of t9 */
    mtc2 $a0, $12
    mtc2 $a1, $13
    mtc2 $a2, $14
    srl $t6, $t8, 16
    andi $t6, $t6, 1           /* retry on (slots 0, 2, 3) */
    NCLIP
    mfc2 $t7, $24
    nop
    bgez $t7, .Ld_front
    nop
    bgez $t9, .Ld_back         /* a triangle has no retry */
    nop
    beqz $t6, .Ld_back
    nop
    mtc2 $a0, $12
    mtc2 $a2, $13
    mtc2 $a3, $14
    nop
    nop
    NCLIP
    mfc2 $t7, $24
    nop
    bltz $t7, .Ld_back
    nop
.Ld_front:
    SCREEN .Ld_next, .Ld_out
    lw $t9, CX_AFFINEZ($s0)
    lw $t0, CX_TMP($s0)
    slt $at, $v0, $t9          /* nearer than the perspective limit: the edge rule (P05c) */
    beqz $at, 95f
    lw $t1, CX_TMP + 4($s0)
    lw $t2, CX_TMP + 8($s0)
    lw $t3, CX_TMP + 12($s0)
    addu $t0, $t0, $s6
    lw $t0, 0($t0)
    addu $t1, $t1, $s6
    lw $t1, 0($t1)
    addu $t2, $t2, $s6
    lw $t2, 0($t2)
    addu $t3, $t3, $s6
    lw $t3, 0($t3)
    nop
    EDGES .Ld_out
95:
    andi $t0, $t8, 0xffff      /* texture reference */
    sll $t1, $t0, 1
    addu $t1, $t1, $t0
    sll $t1, $t1, 2
    addu $t1, $t1, $s3         /* t1 = &tref[i] */
    BUCKET $s8
    lw $t3, 0($t1)
    lw $t4, 4($t1)
    lw $t5, 8($t1)
    lw $t2, CX_FADEZ($s0)
    sw $t3, 12($s4)            /* every packet: word 3 = uv0 | CLUT */
    slt $t2, $t2, $v1          /* t2 = faded */
    lw $t3, CX_FLATZ($s0)
    sll $t9, $t8, 8            /* quad -> sign */
    slt $t3, $t3, $v0
    bnez $t3, .Ld_flat
    nop
    bnez $t2, .Ld_fade
    nop
    bgez $t9, .Ld_tri
    nop
    /* Gouraud quad 3Ch, GPU order slots 0, 1, 3, 2 */
    sw $t4, 24($s4)
    srl $t3, $t5, 16
    sw $t3, 36($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 48($s4)
    sw $a0, 8($s4)
    sw $a1, 20($s4)
    sw $a3, 32($s4)
    sw $a2, 44($s4)
    lw $a0, CX_TMP($s0)
    lw $a1, CX_TMP + 4($s0)
    lw $a2, CX_TMP + 8($s0)
    lw $a3, CX_TMP + 12($s0)
    VCOL $a0, 0x3c
    sw $t5, 4($s4)
    VCOL $a1, 0
    sw $t5, 16($s4)
    VCOL $a3, 0
    sw $t5, 28($s4)
    VCOL $a2, 0
    sw $t5, 40($s4)
    LINK 12
    COUNT CX_FACES
.Ld_next:
    addiu $s1, $s1, 8
    bne $s1, $s2, .Ld_loop
    nop
.Ld_done:
    STOREQ
    EPILOGUE

    /* Gouraud triangle 34h */
.Ld_tri:
    sw $t4, 24($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 36($s4)
    sw $a0, 8($s4)
    sw $a1, 20($s4)
    sw $a2, 32($s4)
    lw $a0, CX_TMP($s0)
    lw $a1, CX_TMP + 4($s0)
    lw $a2, CX_TMP + 8($s0)
    nop
    VCOL $a0, 0x34
    sw $t5, 4($s4)
    VCOL $a1, 0
    sw $t5, 16($s4)
    VCOL $a2, 0
    sw $t5, 28($s4)
    LINK 9
    COUNT CX_FACES
    b .Ld_next
    nop

    /* faded Gouraud: the same packets, every colour through .Lfade at its vertex's depth */
.Ld_fade:
    COUNT CX_FOGGED
    bgez $t9, .Ld_ftri
    nop
    sw $t4, 24($s4)
    srl $t3, $t5, 16
    sw $t3, 36($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 48($s4)
    sw $a0, 8($s4)
    sw $a1, 20($s4)
    sw $a3, 32($s4)
    sw $a2, 44($s4)
    lw $a0, CX_TMP($s0)
    lw $a1, CX_TMP + 4($s0)
    lw $a2, CX_TMP + 8($s0)
    lw $a3, CX_TMP + 12($s0)
    VCOL $a0, 0x3c
    TMPZ 0
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 4($s4)
    VCOL $a1, 0
    TMPZ 1
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 16($s4)
    VCOL $a3, 0
    TMPZ 3
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 28($s4)
    VCOL $a2, 0
    TMPZ 2
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 40($s4)
    LINK 12
    COUNT CX_FACES
    b .Ld_next
    nop
.Ld_ftri:
    sw $t4, 24($s4)
    andi $t5, $t5, 0xffff
    sw $t5, 36($s4)
    sw $a0, 8($s4)
    sw $a1, 20($s4)
    sw $a2, 32($s4)
    lw $a0, CX_TMP($s0)
    lw $a1, CX_TMP + 4($s0)
    lw $a2, CX_TMP + 8($s0)
    nop
    VCOL $a0, 0x34
    TMPZ 0
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 4($s4)
    VCOL $a1, 0
    TMPZ 1
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 16($s4)
    VCOL $a2, 0
    TMPZ 2
    jal .Lfade
    lw $t6, 0($t6)
    sw $t5, 28($s4)
    LINK 9
    COUNT CX_FACES
    b .Ld_next
    nop

    /* flat-textured (reserve step 1): slot 0's colour, faded at slot 0's depth; 2Ch quad / 24h triangle */
.Ld_flat:
    sw $a0, 8($s4)
    sw $t4, 20($s4)
    sw $a1, 16($s4)
    lw $a0, CX_TMP($s0)
    bgez $t9, 1f
    andi $t3, $t5, 0xffff
    srl $t5, $t5, 16
    sw $t5, 28($s4)
    sw $a3, 24($s4)
    sw $t3, 36($s4)
    sw $a2, 32($s4)
    VCOL $a0, 0x2c
    beqz $t2, 2f
    nop
    COUNT CX_FOGGED
    TMPZ 0
    jal .Lfade
    lw $t6, 0($t6)
2:  sw $t5, 4($s4)
    LINK 9
    b 3f
    nop
1:  sw $a2, 24($s4)
    sw $t3, 28($s4)
    VCOL $a0, 0x24
    beqz $t2, 2f
    nop
    COUNT CX_FOGGED
    TMPZ 0
    jal .Lfade
    lw $t6, 0($t6)
2:  sw $t5, 4($s4)
    LINK 7
3:  COUNT CX_FACES
    COUNT CX_FLAT
    b .Ld_next
    nop

.Ld_far:
    COUNT CX_FAR
    b .Ld_next
    nop
.Ld_back:
    COUNT CX_BACK
    b .Ld_next
    nop

    /* the general face (C): sr_faceOut(x, quad, s0 | s1 << 16, s2 | s3 << 16, 0, flags & 0x7f, tref) */
.Ld_out:
    STOREQ
    lw $t0, CX_TMP($s0)
    lw $t1, CX_TMP + 4($s0)
    lw $t2, CX_TMP + 8($s0)
    lw $t3, CX_TMP + 12($s0)
    srl $t0, $t0, 2            /* index = offset >> 2 */
    sll $t1, $t1, 14           /* index << 16 */
    or $a2, $t0, $t1
    srl $t2, $t2, 2
    sll $t3, $t3, 14
    or $a3, $t2, $t3
    srl $t0, $t8, 16
    andi $t0, $t0, 0x7f
    sw $t0, 20($sp)
    sw $zero, 16($sp)
    andi $t0, $t8, 0xffff
    sll $t1, $t0, 1
    addu $t1, $t1, $t0
    sll $t1, $t1, 2
    addu $t1, $t1, $s3
    sw $t1, 24($sp)
    srl $a1, $t8, 23
    andi $a1, $a1, 1           /* quad */
    jal sr_faceOut
    move $a0, $s0
    LOADQ
    b .Ld_next
    nop
    .size sr_decoFaces, . - sr_decoFaces

/* ---------------------------------------------------------------------------------------------------------- */
/* Ground grid: one 4 x 4 block of tiles over 25 transformed corners (corner j * 5 + i), tiles from the 256-wide
 * tile map, flat-textured in the grid colour, double-sided, affine, all into the last bucket.
 *   void sr_gridTiles(Ctx *x, const uint8_t *tm, const uint8_t *gvis, const SrTexRef *gtrf, uint32_t colour)
 *   void sr_gridLean(...)  the same block wholly inside every limit: no per-tile test (drawGrid's lean block)
 * s1 tm, s2 gvis, s3 gtrf, s4 q, s5 xy, s6 z, s7 colour, s8 &ot[otLast]; ctx.tmp = k (tile 0..15), tile, corner
 * offset (a x 4), faces before a faceOut call */
.macro GRIDENTRY
    lw $t9, 16($sp)            /* colour, before the frame moves sp */
    PROLOGUE
    move $s0, $a0
    move $s1, $a1
    move $s2, $a2
    move $s3, $a3
    move $s7, $t9
    LOADQ
    lw $s5, CX_XY($s0)
    lw $s6, CX_Z($s0)
    lw $t0, CX_OTLAST($s0)
    lw $s8, CX_OT($s0)
    sll $t0, $t0, 2
    addu $s8, $s8, $t0
    sw $zero, CX_TMP($s0)
.endm

/* the tile k (ctx.tmp[0]) and its corner offset: t3 = tile, t4 = a x 4; a tile not drawn -> \skip */
.macro GRIDTILE skip
    lw $t9, CX_TMP($s0)
    nop
    srl $t0, $t9, 2            /* j */
    andi $t1, $t9, 3           /* i */
    sll $t2, $t0, 8
    addu $t2, $t2, $t1
    addu $t2, $t2, $s1
    lbu $t3, 0($t2)            /* tile */
    addu $t4, $t9, $t0         /* a = 5 j + i = k + j */
    sltiu $at, $t3, 120
    beqz $at, \skip
    addu $t5, $s2, $t3
    lbu $t5, 0($t5)            /* drawn on this course */
    sll $t4, $t4, 2
    beqz $t5, \skip
    sw $t3, CX_TMP + 4($s0)
    sw $t4, CX_TMP + 8($s0)
.endm

/* the flat packet 2Ch of the tile (corners a0 = a, a1 = a+1, a2 = a+6, a3 = a+5; t3 = tile; t5 = colour | 2Ch):
 * GPU order a, a+1, a+5, a+6 */
.macro GRIDPACKET
    sll $t1, $t3, 1
    addu $t1, $t1, $t3
    sll $t1, $t1, 2
    addu $t1, $t1, $s3         /* &gtrf[tile] */
    lw $t2, 0($t1)
    lw $t6, 4($t1)
    lw $t7, 8($t1)
    sw $t5, 4($s4)
    sw $a0, 8($s4)
    sw $t2, 12($s4)
    sw $a1, 16($s4)
    sw $t6, 20($s4)
    sw $a3, 24($s4)
    srl $t2, $t7, 16
    sw $t2, 28($s4)
    sw $a2, 32($s4)
    andi $t7, $t7, 0xffff
    sw $t7, 36($s4)
    move $t0, $s8
    LINK 9
.endm

/* next tile: k += 1, row pointer kept (GRIDTILE derives the row from k) */
.macro GRIDNEXT loop
    lw $t9, CX_TMP($s0)
    nop
    addiu $t9, $t9, 1
    sltiu $at, $t9, 16
    bnez $at, \loop
    sw $t9, CX_TMP($s0)
.endm

    .global sr_gridLean
    .type sr_gridLean, @function
    .align 2
sr_gridLean:
    GRIDENTRY
    lui $at, 0x2c00
    or $s7, $s7, $at
.Lgl_loop:
    GRIDTILE .Lgl_next
    addu $t7, $s5, $t4
    lw $a0, 0($t7)
    lw $a1, 4($t7)
    lw $a2, 24($t7)
    lw $a3, 20($t7)
    move $t5, $s7
    GRIDPACKET
    COUNT CX_FACES
    COUNT CX_FLAT
    COUNT CX_EASY
    COUNT CX_GRIDTILES
.Lgl_next:
    GRIDNEXT .Lgl_loop
    STOREQ
    EPILOGUE
    .size sr_gridLean, . - sr_gridLean

    .global sr_gridTiles
    .type sr_gridTiles, @function
    .align 2
sr_gridTiles:
    GRIDENTRY
.Lg_loop:
    GRIDTILE .Lg_next
    addu $t6, $s6, $t4
    lw $t0, 0($t6)             /* SZ: slot 0 = a, 1 = a+1, 2 = a+6, 3 = a+5 */
    lw $t1, 4($t6)
    lw $t2, 24($t6)
    lw $t3, 20($t6)
    move $v0, $t0
    slt $at, $t1, $t0
    beqz $at, 1f
    move $v1, $t1
    move $v0, $t1
    move $v1, $t0
1:  move $a0, $t2
    slt $at, $t3, $t2
    beqz $at, 2f
    move $a1, $t3
    move $a0, $t3
    move $a1, $t2
2:  slt $at, $a0, $v0
    beqz $at, 3f
    slt $t4, $v1, $a1
    move $v0, $a0
3:  beqz $t4, 4f
    lw $t5, CX_FAR4($s0)
    move $v1, $a1
4:  lw $t6, CX_FOG1($s0)
    slt $at, $t5, $v1          /* a corner past the far distance */
    bnez $at, .Lg_far
    slt $t7, $t6, $v0          /* every corner past the fog end */
    bnez $t7, .Lg_far
    slti $at, $v0, 128         /* nearer than the GTE's limit: general path */
    bnez $at, .Lg_out
    lw $t6, CX_OUTZ($s0)
    nop
    slt $t7, $t6, $v1          /* in the band (variant 3): general path */
    bnez $t7, .Lg_out
    lw $t4, CX_TMP + 8($s0)
    nop
    addu $t7, $s5, $t4
    lw $a0, 0($t7)
    lw $a1, 4($t7)
    lw $a2, 24($t7)
    lw $a3, 20($t7)
    SCREEN .Lg_next, .Lg_out
    lw $t2, CX_FADEZ($s0)
    move $t5, $s7
    slt $t2, $t2, $v1
    beqz $t2, 5f
    lui $at, 0x2c00
    or $t5, $t5, $at
    COUNT CX_FOGGED
    lw $t4, CX_TMP + 8($s0)
    nop
    addu $t4, $t4, $s6
    lw $t6, 0($t4)
    lw $t7, 4($t4)
    lw $t1, 20($t4)
    addu $t6, $t6, $t7
    lw $t7, 24($t4)
    addu $t6, $t6, $t1
    addu $t6, $t6, $t7
    jal .Lfade
    sra $t6, $t6, 2            /* the mean depth */
    b 6f
    nop
5:  or $t5, $t5, $at
6:  lw $t3, CX_TMP + 4($s0)
    nop
    GRIDPACKET
    COUNT CX_FACES
    COUNT CX_FLAT
    COUNT CX_GRIDTILES
.Lg_next:
    GRIDNEXT .Lg_loop
    STOREQ
    EPILOGUE

.Lg_far:
    COUNT CX_FAR
    b .Lg_next
    nop

    /* the general face (C): sr_faceOut(x, 1, a | (a+1) << 16, (a+6) | (a+5) << 16, colour, 2, &gtrf[tile]); the
     * faces it draws count as grid tiles */
.Lg_out:
    STOREQ
    lw $t4, CX_TMP + 8($s0)
    lw $t3, CX_TMP + 4($s0)
    srl $t4, $t4, 2            /* a */
    addiu $t0, $t4, 1
    sll $t0, $t0, 16
    or $a2, $t4, $t0
    addiu $t0, $t4, 5
    sll $t0, $t0, 16
    addiu $t1, $t4, 6
    or $a3, $t1, $t0
    sw $s7, 16($sp)
    li $t0, 2
    sw $t0, 20($sp)
    sll $t1, $t3, 1
    addu $t1, $t1, $t3
    sll $t1, $t1, 2
    addu $t1, $t1, $s3
    sw $t1, 24($sp)
    lw $t0, CX_FACES($s0)
    move $a0, $s0
    sw $t0, CX_TMP + 12($s0)
    jal sr_faceOutRam          /* P16: on the RAM stack (the grid's is on the scratchpad) */
    li $a1, 1
    lw $t0, CX_FACES($s0)
    lw $t1, CX_TMP + 12($s0)
    lw $t2, CX_GRIDTILES($s0)
    subu $t0, $t0, $t1
    addu $t2, $t2, $t0
    sw $t2, CX_GRIDTILES($s0)
    LOADQ
    b .Lg_next
    nop
    .size sr_gridTiles, . - sr_gridTiles

/* ---------------------------------------------------------------------------------------------------------- */
/* void sr_gridCorners(const GridCorners *g): the 25 corners of a ground block (j * 5 + i at x0 + i sx, z0 + j sz,
 * 1/16 world units, >> 4 as drawGrid built them), built in registers and sent through RTPT three at a time; the
 * corner records (for the clip path) and SXY / SZ written as transform() writes them (27 slots, the last two
 * spare). g: x0, z0, sx, sz, rgb << 16, SrVertex *gv, uint32_t *xy, int32_t *z. */
.macro GCORNER r0, r1
    sra $a1, $t8, 4
    andi $a1, $a1, 0xffff
    sra $a2, $t9, 4
    andi $a2, $a2, 0xffff
    or $a2, $a2, $t4
    sw $a1, 0($t5)
    sw $a2, 4($t5)
    mtc2 $a1, \r0
    mtc2 $a2, \r1
    addiu $t5, $t5, 8
    addiu $v0, $v0, 1          /* next column, or the next row's first */
    addu $t8, $t8, $t2
    xori $at, $v0, 5
    bnez $at, 71f
    nop
    move $v0, $zero
    move $t8, $t0
    addu $t9, $t9, $t3
71:
.endm

    .global sr_gridCorners
    .type sr_gridCorners, @function
    .align 2
sr_gridCorners:
    lw $t0, 0($a0)
    lw $t1, 4($a0)
    lw $t2, 8($a0)
    lw $t3, 12($a0)
    lw $t4, 16($a0)
    lw $t5, 20($a0)
    lw $t6, 24($a0)
    lw $t7, 28($a0)
    move $t8, $t0
    move $t9, $t1
    move $v0, $zero
    li $v1, 9
1:  GCORNER $0, $1
    GCORNER $2, $3
    GCORNER $4, $5
    cop2 0x0280030             /* RTPT */
    swc2 $12, 0($t6)
    swc2 $13, 4($t6)
    swc2 $14, 8($t6)
    swc2 $17, 0($t7)
    swc2 $18, 4($t7)
    swc2 $19, 8($t7)
    addiu $t6, $t6, 12
    addiu $v1, $v1, -1
    bnez $v1, 1b
    addiu $t7, $t7, 12
    jr $ra
    nop
    .size sr_gridCorners, . - sr_gridCorners

/* P16 phase 1: the grid pass runs with its stack on the scratchpad (render/spcall.h sr_spCallLow, 412 bytes), but
 * the general face's C path (sr_faceOut: slowFace, cell, emitPoly) needs about 800 more: the grid's tiles call it
 * through here, on the RAM stack the pass left (g_srRamSp, stored by sr_spCallLow), with sr_faceOut's three stack
 * arguments copied. */
    .section .text.sr_faceOutRam, "ax", @progbits
    .global sr_faceOutRam
    .type sr_faceOutRam, @function
sr_faceOutRam:
    lui $t0, %hi(g_srRamSp)
    lw $t0, %lo(g_srRamSp)($t0)
    lw $t1, 16($sp)
    addiu $t0, $t0, -40
    lw $t2, 20($sp)
    sw $t1, 16($t0)
    lw $t1, 24($sp)
    sw $t2, 20($t0)
    sw $t1, 24($t0)
    sw $ra, 32($t0)
    sw $sp, 36($t0)
    jal sr_faceOut
    move $sp, $t0
    lw $ra, 32($sp)
    lw $sp, 36($sp)
    jr $ra
    nop
    .size sr_faceOutRam, . - sr_faceOutRam
