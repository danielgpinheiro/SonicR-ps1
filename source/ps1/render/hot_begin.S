# P16 0.2: the race frame's hot block (build.mk SR_FIRST) starts and ends on a 4 KiB boundary, so an edit outside it
# does not move its loops in the 4 KiB direct-mapped I-cache, and an edit inside it does not move the code after it.
    .section .text.sr_hot_begin,"ax",@progbits
    .balign 4096
    .globl sr_hot_begin
sr_hot_begin:
