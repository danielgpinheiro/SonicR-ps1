/* Sonic R PS1 C library (P07): the game's unistd.h. Only what the shared code uses; see source/ps1/libc/README.md. */
#ifndef SR_LIBC_UNISTD_H
#define SR_LIBC_UNISTD_H
int access(const char *, int); int chdir(const char *); unsigned sleep(unsigned); int usleep(unsigned);
#define F_OK 0
#endif
