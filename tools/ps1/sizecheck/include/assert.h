#ifndef SIZECHECK_ASSERT_H
#define SIZECHECK_ASSERT_H
void sizecheck_assert_fail(const char *);
#define assert(x) ((x) ? (void)0 : sizecheck_assert_fail(#x))
#endif
