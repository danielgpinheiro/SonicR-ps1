/*
 * sr_fiberSwap(save, load): the game fiber's context switch (P07, fiber.cpp). Saves the callee-saved state of the
 * o32 ABI (ra, sp, fp, s0-s7, gp) into *save and resumes the one in *load; returns into load's ra. A cooperative
 * switch needs nothing else: both sides switch only from a call, so the caller-saved registers are dead.
 */
    .set noreorder
    .text
    .globl sr_fiberSwap
    .type sr_fiberSwap, @function
sr_fiberSwap:
    sw $ra, 0($a0)
    sw $sp, 4($a0)
    sw $fp, 8($a0)
    sw $s0, 12($a0)
    sw $s1, 16($a0)
    sw $s2, 20($a0)
    sw $s3, 24($a0)
    sw $s4, 28($a0)
    sw $s5, 32($a0)
    sw $s6, 36($a0)
    sw $s7, 40($a0)
    sw $gp, 44($a0)
    lw $ra, 0($a1)
    lw $sp, 4($a1)
    lw $fp, 8($a1)
    lw $s0, 12($a1)
    lw $s1, 16($a1)
    lw $s2, 20($a1)
    lw $s3, 24($a1)
    lw $s4, 28($a1)
    lw $s5, 32($a1)
    lw $s6, 36($a1)
    lw $s7, 40($a1)
    jr $ra
    lw $gp, 44($a1)
    .size sr_fiberSwap, .-sr_fiberSwap
