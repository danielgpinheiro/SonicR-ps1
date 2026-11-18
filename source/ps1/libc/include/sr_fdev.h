/* Sonic R PS1 C library (P07): the stdio device interface (sr_stdio.c), apart so C++ (game/cdfile.cpp) can use it
 * without the game's stdio.h. */
#ifndef SR_LIBC_FDEV_H
#define SR_LIBC_FDEV_H
#ifdef __cplusplus
extern "C" {
#endif
/* Devices. A device's open returns its handle (NULL: not this device's file) and the file's size (reading). */
typedef struct sr_fdev {
    void *(*open)(const char *path, int write, long *size);
    long (*read)(void *h, long pos, void *buf, long n);   /* bytes read */
    long (*write)(void *h, const void *buf, long n);      /* bytes written */
    void (*close)(void *h);
} sr_fdev;
void sr_stdioAddDevice(const sr_fdev *dev); /* tried in the order added */
void sr_stdioSetConsole(void (*out)(const char *s, int n)); /* stdout / stderr (default: nothing) */
#ifdef __cplusplus
}
#endif
#endif
