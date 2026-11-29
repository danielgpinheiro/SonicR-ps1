/*
 * The racers' limbs in assembly (P16 round 7, plan step D2): sr_racerLimb does what render/racers.cpp's
 * transform(), codes() and limbFaces() do for one limb, in the same order and with the same arithmetic, so the
 * primitives, their order in the ordering table and the counters are the C path's (RACERS_ASM=0 builds the C
 * reference; tools/ps1/racers_ab.sh must say IDENTICAL).
 *
 * Why: the C path writes each vertex's screen word, depth and code to main RAM, reads them back for the codes, and
 * a face then reads three or four of each again (seven cycles a main-RAM load on the timing of record). Here each
 * vertex is one 8-byte record, {sxy, sz << 10 | code}, written once straight from the GTE's registers (the codes
 * worked out while the next RTPT runs) into the scratchpad when the limb fits (racers.cpp picks the place), and a
 * face reads its corners' records from there. sz << 10 | code keeps the codes' AND / OR tests one instruction each,
 * and a face's depth sum is the sum of its records' words >> 10 (the codes add up to less than 1,024).
 *
 * The back-face test is NCLIP on the GTE: MAC0 = -cross(a, b, c) of racers.cpp, so ((cross ^ m) - m) > 0 is
 * ((MAC0 ^ ~m) - ~m) > 0.
 *
 * Arguments: racers.cpp's LimbArgs (offsets below, checked there). The limb's rotation and translation are in the
 * GTE already (setLimb).
 */

#define LA_VERTS 0
#define LA_NV 4
#define LA_FACES 8
#define LA_NF 12
#define LA_REC 16     /* where the records go (the limb's first vertex) */
#define LA_RGB 20     /* s_rgb (indexed by the pack's vertex numbers) */
#define LA_Q 24
#define LA_QEND 28
#define LA_OT 32
#define LA_LAST 36
#define LA_NMIRROR 40 /* ~mirror */
#define LA_SHIFT 44   /* the ordering table's shift + 10 */
#define LA_FAR 48
#define LA_FACES_N 52
#define LA_OUT_N 56
#define LA_FULL_N 60
#define LA_VFIRST 64

#define FR_SIZE 48

#define NCLIP cop2 0x1400006
#define RTPT cop2 0x0280030

#define K_FAR 1
#define K_EDGES 30
#define K_NEAR 32
#define K_UNSAFE 64

    .set reorder
    .set noat
    .section .text.sr_racerLimb, "ax", @progbits
    .global sr_racerLimb
    .type sr_racerLimb, @function

/* code of one vertex: out = sz << 10 | code; xy, z in; clobbers at, t3, t4, t5 (s3 = farSz) */
.macro CODE out, xy, z
    sll $t3, \xy, 16
    sra $t3, $t3, 16           /* x */
    sra $t4, \xy, 16           /* y */
    slt \out, $s3, \z          /* z > farSz: kFar */
    slti $at, $t3, 0
    sll $at, $at, 1
    or \out, \out, $at         /* x < 0: kLeft */
    slti $at, $t3, 320
    xori $at, $at, 1
    sll $at, $at, 2
    or \out, \out, $at         /* x > 319: kRight */
    slti $at, $t4, 0
    sll $at, $at, 3
    or \out, \out, $at         /* y < 0: kTop */
    slti $at, $t4, 240
    xori $at, $at, 1
    sll $at, $at, 4
    or \out, \out, $at         /* y > 239: kBottom */
    slti $at, \z, 128
    sll $at, $at, 5
    or \out, \out, $at         /* z < 128: kNear */
    addiu $t5, $t3, 352
    sltiu $t5, $t5, 1024
    addiu $at, $t4, 136
    sltiu $at, $at, 512
    and $at, $at, $t5
    xori $at, $at, 1
    sll $at, $at, 6
    or \out, \out, $at         /* outside x -352..671 or y -136..375: kUnsafe */
    sll $at, \z, 10
    or \out, \out, $at
.endm

sr_racerLimb:
    addiu $sp, $sp, -FR_SIZE
    sw $ra, 0($sp)
    sw $fp, 4($sp)
    sw $s0, 8($sp)
    sw $s1, 12($sp)
    sw $s2, 16($sp)
    sw $s3, 20($sp)
    sw $s4, 24($sp)
    sw $s5, 28($sp)
    sw $s6, 32($sp)
    sw $s7, 36($sp)
    sw $a0, 40($sp)

    /* ---- transform + codes: s0 vertex, s1 record, s2 vertices left, s3 farSz ---- */
    lw $s0, LA_VERTS($a0)
    lw $s2, LA_NV($a0)
    lw $s1, LA_REC($a0)
    lw $s3, LA_FAR($a0)
    blez $s2, 20f
    lwc2 $0, 0($s0)
    lwc2 $1, 4($s0)
    lwc2 $2, 8($s0)
    lwc2 $3, 12($s0)
    lwc2 $4, 16($s0)
    lwc2 $5, 20($s0)
    nop
    nop
    RTPT
10: mfc2 $t0, $12
    mfc2 $t1, $13
    mfc2 $t2, $14
    mfc2 $a1, $17
    mfc2 $a2, $18
    mfc2 $a3, $19
    addiu $s0, $s0, 24
    addiu $s2, $s2, -3
    blez $s2, 11f
    lwc2 $0, 0($s0)
    lwc2 $1, 4($s0)
    lwc2 $2, 8($s0)
    lwc2 $3, 12($s0)
    lwc2 $4, 16($s0)
    lwc2 $5, 20($s0)
    nop
    nop
    RTPT
11: sw $t0, 0($s1)
    sw $t1, 8($s1)
    sw $t2, 16($s1)
    CODE $t6, $t0, $a1
    sw $t6, 4($s1)
    CODE $t6, $t1, $a2
    sw $t6, 12($s1)
    CODE $t6, $t2, $a3
    sw $t6, 20($s1)
    addiu $s1, $s1, 24
    bgtz $s2, 10b

    /* ---- faces: s0 face, s1 end, s2 records - vfirst * 8, s3 s_rgb, s4 q, s5 qEnd, s6 ot, s7 shift,
     * fp ~mirror ---- */
20: lw $s0, LA_FACES($a0)
    lw $t0, LA_NF($a0)
    lw $t1, LA_VFIRST($a0)
    sll $t2, $t0, 2
    addu $t2, $t2, $t0
    sll $t2, $t2, 2            /* nf * 20 */
    addu $s1, $s0, $t2
    lw $s2, LA_REC($a0)
    sll $t2, $t1, 3
    subu $s2, $s2, $t2
    lw $s3, LA_RGB($a0)
    lw $s4, LA_Q($a0)
    lw $s5, LA_QEND($a0)
    lw $s6, LA_OT($a0)
    lw $s7, LA_SHIFT($a0)
    lw $fp, LA_NMIRROR($a0)

30: beq $s0, $s1, 90f
    lw $t0, 0($s0)
    lw $t1, 4($s0)
    sll $t3, $t0, 3
    andi $t3, $t3, 0xfff8
    srl $t4, $t0, 13
    andi $t4, $t4, 0xfff8
    sll $t5, $t1, 3
    andi $t5, $t5, 0xfff8
    srl $t6, $t1, 13
    andi $t6, $t6, 0xfff8
    addu $t3, $t3, $s2         /* records of the corners */
    addu $t4, $t4, $s2
    addu $t5, $t5, $s2
    addu $t6, $t6, $s2
    lw $a1, 4($t3)             /* zc0 */
    lw $a2, 4($t4)             /* zc1 */
    lw $a3, 4($t5)             /* zc2 */
    lw $t8, 16($s0)            /* page | flags << 8 */
    and $at, $a1, $a2
    and $at, $at, $a3
    andi $at, $at, K_FAR
    bnez $at, 80f              /* all three first corners far */
    srl $t7, $t8, 8
    andi $t7, $t7, 0xff        /* flags */
    andi $at, $t7, 4
    bnez $at, 40f              /* two-sided */
    lw $t0, 0($t3)
    lw $t1, 0($t4)
    lw $t2, 0($t5)
    mtc2 $t0, $12
    mtc2 $t1, $13
    mtc2 $t2, $14
    nop
    nop
    NCLIP
    mfc2 $at, $24
    nop
    xor $at, $at, $fp
    subu $at, $at, $fp
    blez $at, 40f              /* front */
    andi $at, $t7, 3
    xori $at, $at, 3
    bnez $at, 80f              /* (flags & 3) != 3: back */
    lw $t1, 0($t6)
    mtc2 $t0, $12
    mtc2 $t2, $13
    mtc2 $t1, $14
    nop
    nop
    NCLIP
    mfc2 $at, $24
    nop
    xor $at, $at, $fp
    subu $at, $at, $fp
    bgtz $at, 80f              /* the second half is a back face too */

40: andi $t9, $t7, 1           /* quad */
    move $v0, $zero            /* zc3 */
    beqz $t9, 41f
    lw $v0, 4($t6)
41: or $at, $a1, $a2
    or $at, $at, $a3
    or $at, $at, $v0           /* any */
    andi $t0, $at, K_NEAR
    bnez $t0, 70f              /* a corner too near */
    andi $t0, $at, K_UNSAFE
    bnez $t0, 50f
    and $at, $a1, $a2
    and $at, $at, $a3
    andi $at, $at, K_EDGES
    bnez $at, 70f              /* a b c off one edge */
    beqz $t9, 60f
    and $at, $a1, $a3
    and $at, $at, $v0
    andi $at, $at, K_EDGES
    bnez $at, 70f              /* a c d off one edge */
    b 60f

50: lw $t0, 0($t3)             /* tooBig(a, b, c) || (quad && tooBig(a, c, e)) */
    lw $t1, 0($t4)
    lw $t2, 0($t5)
    bal 100f
    bnez $at, 70f
    beqz $t9, 60f
    lw $t0, 0($t3)
    lw $t1, 0($t5)
    lw $t2, 0($t6)
    bal 100f
    bnez $at, 70f

60: addiu $at, $s4, 52         /* q + 13 words > qEnd: full */
    sltu $at, $s5, $at
    bnez $at, 75f
    /* depth: the records' words summed (the codes below bit 10) */
    beqz $t9, 61f
    addu $a1, $a1, $a2
    addu $a1, $a1, $a3
    addu $a1, $a1, $v0
    b 62f
61: addu $a1, $a1, $a2
    sll $a3, $a3, 1
    addu $a1, $a1, $a3
62: srlv $a1, $a1, $s7
    bgtz $a1, 63f
    li $a1, 1
63: lw $at, 40($sp)
    nop
    lw $at, LA_LAST($at)
    nop
    slt $t0, $at, $a1
    beqz $t0, 64f
    move $a1, $at
64: /* the clut / tpage halves of page (pf & 1): PLAYER00 (320, 256) CLUT (0, 509), PLAYER01 (448, 256) CLUT (0, 510) */
    andi $t0, $t8, 1
    sll $t1, $t0, 22           /* page * (64 << 16) */
    lui $a2, 0x7f40
    addu $a2, $a2, $t1         /* clut << 16 */
    sll $t1, $t0, 17           /* page * (2 << 16) */
    lui $a3, 0x0095
    addu $a3, $a3, $t1         /* tpage << 16 */
    /* rgb of a corner: s3 + (record - s2) / 2 */
    subu $t3, $t3, $s2
    srl $t0, $t3, 1
    addu $t0, $t0, $s3         /* &rgb[i0] */
    addu $t3, $t3, $s2
    subu $t4, $t4, $s2
    srl $t1, $t4, 1
    addu $t1, $t1, $s3         /* &rgb[i1] */
    addu $t4, $t4, $s2
    subu $t5, $t5, $s2
    srl $t2, $t5, 1
    addu $t2, $t2, $s3         /* &rgb[i2] */
    addu $t5, $t5, $s2
    lw $t7, 8($s0)             /* uv01 */
    lw $t8, 12($s0)            /* uv23 */
    bnez $t9, 65f
    /* triangle: 0x34 | rgb0, a, uv0 | clut, rgb1, b, uv1 | tpage, rgb2, c, uv2 */
    lw $at, 0($t0)
    lui $v0, 0x3400
    or $at, $at, $v0
    sw $at, 4($s4)
    lw $at, 0($t3)
    nop
    sw $at, 8($s4)
    andi $at, $t7, 0xffff
    or $at, $at, $a2
    sw $at, 12($s4)
    lw $at, 0($t1)
    nop
    sw $at, 16($s4)
    lw $at, 0($t4)
    nop
    sw $at, 20($s4)
    srl $at, $t7, 16
    or $at, $at, $a3
    sw $at, 24($s4)
    lw $at, 0($t2)
    nop
    sw $at, 28($s4)
    lw $at, 0($t5)
    nop
    sw $at, 32($s4)
    andi $at, $t8, 0xffff
    sw $at, 36($s4)
    lui $t7, 0x0900            /* nw 9 << 24 */
    li $t9, 40
    b 66f
65: /* quad, the GPU's order B A C D: 0x3c | rgb1, b, uv1 | clut, rgb0, a, uv0 | tpage, rgb2, c, uv2, rgb3, d, uv3 */
    subu $t6, $t6, $s2
    srl $v1, $t6, 1
    addu $v1, $v1, $s3         /* &rgb[i3] */
    addu $t6, $t6, $s2
    lw $at, 0($t1)
    lui $v0, 0x3c00
    or $at, $at, $v0
    sw $at, 4($s4)
    lw $at, 0($t4)
    nop
    sw $at, 8($s4)
    srl $at, $t7, 16
    or $at, $at, $a2
    sw $at, 12($s4)
    lw $at, 0($t0)
    nop
    sw $at, 16($s4)
    lw $at, 0($t3)
    nop
    sw $at, 20($s4)
    andi $at, $t7, 0xffff
    or $at, $at, $a3
    sw $at, 24($s4)
    lw $at, 0($t2)
    nop
    sw $at, 28($s4)
    lw $at, 0($t5)
    nop
    sw $at, 32($s4)
    andi $at, $t8, 0xffff
    sw $at, 36($s4)
    lw $at, 0($v1)
    nop
    sw $at, 40($s4)
    lw $at, 0($t6)
    nop
    sw $at, 44($s4)
    srl $at, $t8, 16
    sw $at, 48($s4)
    lui $t7, 0x0c00            /* nw 12 << 24 */
    li $t9, 52
66: /* link: q[0] = nw << 24 | ot[z].head & 0xffffff; ot[z].head = q & 0xffffff */
    sll $a1, $a1, 2
    addu $a1, $a1, $s6
    lw $at, 0($a1)
    lui $t0, 0x00ff
    ori $t0, $t0, 0xffff
    and $at, $at, $t0
    or $at, $at, $t7
    sw $at, 0($s4)
    and $t1, $s4, $t0
    sw $t1, 0($a1)
    addu $s4, $s4, $t9
    lw $t0, 40($sp)
    nop
    lw $at, LA_FACES_N($t0)
    nop
    addiu $at, $at, 1
    sw $at, LA_FACES_N($t0)
    b 80f

70: lw $t0, 40($sp)            /* left out (near / size) */
    nop
    lw $at, LA_OUT_N($t0)
    nop
    addiu $at, $at, 1
    sw $at, LA_OUT_N($t0)
    b 80f
75: lw $t0, 40($sp)            /* buffer full */
    nop
    lw $at, LA_FULL_N($t0)
    nop
    addiu $at, $at, 1
    sw $at, LA_FULL_N($t0)
80: addiu $s0, $s0, 20
    b 30b

90: lw $a0, 40($sp)
    nop
    sw $s4, LA_Q($a0)
    lw $ra, 0($sp)
    lw $fp, 4($sp)
    lw $s0, 8($sp)
    lw $s1, 12($sp)
    lw $s2, 16($sp)
    lw $s3, 20($sp)
    lw $s4, 24($sp)
    lw $s5, 28($sp)
    lw $s6, 32($sp)
    lw $s7, 36($sp)
    addiu $sp, $sp, FR_SIZE
    jr $ra

/* tooBig(t0, t1, t2) -> at (racers.cpp): the box of the three screen words wider than 1,023, taller than 511, or off
 * the screen. Clobbers t0, t1, t2, v1, a0, t7, at; v0 (the face's zc3) is kept in the frame's spare word. */
100: sw $v0, 44($sp)
    sll $v1, $t0, 16
    sra $v1, $v1, 16           /* x0 */
    move $a0, $v1              /* x1 */
    sra $t0, $t0, 16           /* y0 */
    move $t7, $t0              /* y1 */
    .irp p, $t1, $t2
    sll $at, \p, 16
    sra $at, $at, 16           /* x */
    slt $v0, $at, $v1
    beqz $v0, 1f
    move $v1, $at
1:  slt $v0, $a0, $at
    beqz $v0, 2f
    move $a0, $at
2:  sra $at, \p, 16           /* y */
    slt $v0, $at, $t0
    beqz $v0, 3f
    move $t0, $at
3:  slt $v0, $t7, $at
    beqz $v0, 4f
    move $t7, $at
4:
    .endr
    lw $v0, 44($sp)
    subu $at, $a0, $v1
    slti $at, $at, 1024
    beqz $at, 9f               /* x1 - x0 > 1023 */
    subu $at, $t7, $t0
    slti $at, $at, 512
    beqz $at, 9f               /* y1 - y0 > 511 */
    bltz $a0, 9f               /* x1 < 0 */
    bltz $t7, 9f               /* y1 < 0 */
    slti $at, $v1, 320
    beqz $at, 9f               /* x0 > 319 */
    slti $at, $t0, 240
    beqz $at, 9f               /* y0 > 239 */
    move $at, $zero
    jr $ra
9:  li $at, 1
    jr $ra
    .size sr_racerLimb, . - sr_racerLimb
