/* P11 WP4 (EXTRA_LDSCRIPT, read after ps-exe.ld): the heap ends at the course arena (front.ld). */
__stack_start = __sr_arena_course;
ASSERT(__bss_end <= __sr_arena_course, "the image's .bss runs into the course arena");
ASSERT(__sr_front_end + 4K + SIZEOF(.cardwork) <= __sr_arena_course + __sr_arena_course_bytes, "the front end's overlay is past the course arena");
