/*
 * Sonic R PS1 C library (P07): stdio for the shared game code.
 *
 * A FILE is a handle of a device (sr_fdev, stdio.h). Reading devices answer read(pos, n) and give the size at open
 * (the CD: platform/cdfile.cpp); writing devices take the bytes in order (the test kind's RAM sinks). No buffering
 * here: the CD device keeps its own sector cache. The printf family is nugget's xprintf (common/libc/xprintf.c).
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "include/stdio.h"
#include "include/stdlib.h"
#include "include/string.h"

/* nugget common/libc/xprintf.h (its header pulls psxlibc's own declarations, so the prototypes are repeated) */
int vxprintf(void (*func)(const char *, int, void *), void *opaque, const char *fmt, va_list ap);

struct sr_file {
    const sr_fdev *dev;
    void *h;
    long pos, size;
    unsigned char write, eof, err, used;
    char name[20]; /* the path's tail, for the message when the table is full */
};
void sr_consoleStop(const char *why); /* game/platform_ps1.c: red screen, never returns */

#define SR_MAX_FILES 8
#define SR_MAX_DEVICES 4
static struct sr_file s_files[SR_MAX_FILES];
static struct sr_file s_console[3]; /* stdin, stdout, stderr: no device */
FILE *stdin = &s_console[0], *stdout = &s_console[1], *stderr = &s_console[2];
static const sr_fdev *s_devs[SR_MAX_DEVICES];
static int s_ndevs;
static void (*s_consoleOut)(const char *s, int n);

void sr_stdioAddDevice(const sr_fdev *dev)
{
    if (s_ndevs < SR_MAX_DEVICES) s_devs[s_ndevs++] = dev;
}

void sr_stdioSetConsole(void (*out)(const char *s, int n)) { s_consoleOut = out; }

static int isConsole(FILE *f) { return f == stdin || f == stdout || f == stderr; }

FILE *fopen(const char *path, const char *mode)
{
    if (!path || !mode) return NULL;
    int write = mode[0] == 'w' || mode[0] == 'a' || strchr(mode, '+') != NULL;
    struct sr_file *f = NULL;
    for (int i = 0; i < SR_MAX_FILES; i++) {
        if (!s_files[i].used) {
            f = &s_files[i];
            break;
        }
    }
    if (!f) { /* a full table is a leak or a limit, never "file not found" */
        static char msg[SR_MAX_FILES * 22 + 40];
        int n = snprintf(msg, sizeof(msg), "stdio: no free FILE for %s; open:", path);
        for (int i = 0; i < SR_MAX_FILES && n < (int)sizeof(msg) - 22; i++) n += snprintf(msg + n, sizeof(msg) - n, " %s", s_files[i].name);
        sr_consoleStop(msg);
    }
    for (int d = 0; d < s_ndevs; d++) {
        long size = 0;
        if (write && !s_devs[d]->write) continue;
        if (!write && !s_devs[d]->read) continue;
        void *h = s_devs[d]->open(path, write, &size);
        if (h) {
            memset(f, 0, sizeof(*f));
            f->dev = s_devs[d];
            f->h = h;
            f->size = size;
            f->write = (unsigned char)write;
            f->used = 1;
            size_t len = strlen(path);
            strncpy(f->name, len >= sizeof(f->name) ? path + len - (sizeof(f->name) - 1) : path, sizeof(f->name) - 1);
            return f;
        }
    }
    return NULL;
}

int fclose(FILE *f)
{
    if (!f || isConsole(f) || !f->used) return EOF;
    if (f->dev->close) f->dev->close(f->h);
    f->used = 0;
    return 0;
}

size_t fread(void *buf, size_t size, size_t n, FILE *f)
{
    if (!f || isConsole(f) || f->write || size == 0 || n == 0) return 0;
    long want = (long)(size * n);
    long left = f->size - f->pos;
    if (left <= 0) {
        f->eof = 1;
        return 0;
    }
    if (want > left) want = left;
    long got = f->dev->read(f->h, f->pos, buf, want);
    if (got < 0) {
        f->err = 1;
        return 0;
    }
    f->pos += got;
    if (got < (long)(size * n)) f->eof = 1;
    return (size_t)got / size;
}

size_t fwrite(const void *buf, size_t size, size_t n, FILE *f)
{
    if (!f || size == 0 || n == 0) return 0;
    if (isConsole(f)) {
        if (f != stdin && s_consoleOut) s_consoleOut((const char *)buf, (int)(size * n));
        return n;
    }
    if (!f->write) return 0;
    long put = f->dev->write(f->h, buf, (long)(size * n));
    if (put < 0) {
        f->err = 1;
        return 0;
    }
    f->pos += put;
    return (size_t)put / size;
}

int fseek(FILE *f, long off, int whence)
{
    if (!f || isConsole(f) || f->write) return -1;
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? f->pos : f->size;
    long p = base + off;
    if (p < 0) return -1;
    f->pos = p;
    f->eof = 0;
    return 0;
}

long ftell(FILE *f) { return (!f || isConsole(f)) ? -1 : f->pos; }
void rewind(FILE *f) { fseek(f, 0, SEEK_SET); if (f && !isConsole(f)) f->err = 0; }
int feof(FILE *f) { return f && !isConsole(f) ? f->eof : 0; }
int ferror(FILE *f) { return f && !isConsole(f) ? f->err : 0; }
int fflush(FILE *f) { (void)f; return 0; }

int fgetc(FILE *f)
{
    unsigned char c;
    return fread(&c, 1, 1, f) == 1 ? c : EOF;
}

char *fgets(char *s, int n, FILE *f)
{
    int i = 0;
    if (n <= 0) return NULL;
    while (i < n - 1) {
        int c = fgetc(f);
        if (c == EOF) break;
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    if (i == 0) return NULL;
    s[i] = 0;
    return s;
}

int fputc(int c, FILE *f)
{
    unsigned char b = (unsigned char)c;
    return fwrite(&b, 1, 1, f) == 1 ? c : EOF;
}

int fputs(const char *s, FILE *f) { return fwrite(s, 1, strlen(s), f) == strlen(s) ? 0 : EOF; }
int puts(const char *s) { fputs(s, stdout); return fputc('\n', stdout); }
int putchar(int c) { return fputc(c, stdout); }
int remove(const char *path) { (void)path; return -1; }
int rename(const char *from, const char *to) { (void)from; (void)to; return -1; }

/* printf family on nugget's vxprintf */
static void fileOut(const char *txt, int n, void *arg) { fwrite(txt, 1, (size_t)n, (FILE *)arg); }

int vfprintf(FILE *f, const char *fmt, va_list ap) { return vxprintf(fileOut, f, fmt, ap); }
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }

int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return r;
}

int snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}

int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsprintf(buf, fmt, ap);
    va_end(ap);
    return r;
}

/* sscanf: the conversions the shared and oracle code use: %d %i %u %x %ld %lu %lx %s %c, field widths, literal
 * characters and white space. */
int vsscanf(const char *s, const char *fmt, va_list ap)
{
    int n = 0;
    while (*fmt) {
        if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n') {
            while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            if (*s != *fmt) break;
            s++;
            fmt++;
            continue;
        }
        fmt++;
        int width = 0, isLong = 0;
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        while (*fmt == 'l' || *fmt == 'h') isLong |= *fmt++ == 'l';
        char conv = *fmt++;
        if (conv == 'c') {
            if (!*s) break;
            *va_arg(ap, char *) = *s++;
            n++;
            continue;
        }
        while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
        if (!*s) break;
        if (conv == 's') {
            char *d = va_arg(ap, char *);
            int k = 0;
            while (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r' && (!width || k < width)) d[k++] = *s++;
            d[k] = 0;
            n++;
            continue;
        }
        int base = conv == 'x' || conv == 'X' ? 16 : conv == 'i' ? 0 : 10;
        char *end;
        unsigned long v = conv == 'd' || conv == 'i' ? (unsigned long)strtol(s, &end, base) : strtoul(s, &end, base);
        if (end == s) break;
        s = end;
        if (conv == 'd' || conv == 'i') {
            if (isLong) *va_arg(ap, long *) = (long)v;
            else *va_arg(ap, int *) = (int)v;
        } else {
            if (isLong) *va_arg(ap, unsigned long *) = v;
            else *va_arg(ap, unsigned int *) = (unsigned int)v;
        }
        n++;
    }
    return n;
}

int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsscanf(s, fmt, ap);
    va_end(ap);
    return n;
}

/* fscanf, one line at a time: the only use (oracle/bot.c's path file) reads a fixed record per line. EOF at the end. */
int fscanf(FILE *f, const char *fmt, ...)
{
    char line[256];
    if (!fgets(line, sizeof(line), f)) return EOF;
    va_list ap;
    va_start(ap, fmt);
    int n = vsscanf(line, fmt, ap);
    va_end(ap);
    return n;
}
