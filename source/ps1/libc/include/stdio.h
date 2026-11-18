/* Sonic R PS1 C library (P07): the shared game code's stdio. Files are opened through devices (sr_stdio.c): the
 * CD for reading (platform/cdfile.cpp, P07 WP3) and, in the test kind, RAM sinks for the oracle's outputs (WP4).
 * See source/ps1/libc/README.md. */
#ifndef SR_LIBC_STDIO_H
#define SR_LIBC_STDIO_H
#include <stddef.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct sr_file FILE;
extern FILE *stdin, *stdout, *stderr;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *f);
size_t fread(void *buf, size_t size, size_t n, FILE *f);
size_t fwrite(const void *buf, size_t size, size_t n, FILE *f);
int fseek(FILE *f, long off, int whence);
long ftell(FILE *f);
void rewind(FILE *f);
int feof(FILE *f);
int ferror(FILE *f);
int fflush(FILE *f);
int fgetc(FILE *f);
#define getc(f) fgetc(f)
char *fgets(char *s, int n, FILE *f);
int fputc(int c, FILE *f);
int fputs(const char *s, FILE *f);
int puts(const char *s);
int putchar(int c);
int printf(const char *fmt, ...);
int vprintf(const char *fmt, va_list ap);
int fprintf(FILE *f, const char *fmt, ...);
int vfprintf(FILE *f, const char *fmt, va_list ap);
int sprintf(char *buf, const char *fmt, ...);
int vsprintf(char *buf, const char *fmt, va_list ap);
int snprintf(char *buf, size_t n, const char *fmt, ...);
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
int sscanf(const char *s, const char *fmt, ...);
int vsscanf(const char *s, const char *fmt, va_list ap);
int fscanf(FILE *f, const char *fmt, ...); /* one line per call (sr_stdio.c) */
int remove(const char *path);
int rename(const char *from, const char *to);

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
