/*
 * Host twin (P07): every fOpen of the shared code, logged when SR_TWIN_FILES names an output file. One line per
 * open: "<mode> <found 0|1> <path>". tools/ps1/twin/files.sh merges the logs of every input log into the list of
 * files a console disc must carry (P07 D27: the NODRAW twin is the console's data set).
 */
#include <stdio.h>
#include <stdlib.h>

FILE *twin_fOpen(const char *path, const char *mode)
{
    static FILE *s_log;
    static int s_init;
    FILE *fp = fopen(path, mode);
    if (!s_init) {
        const char *out = getenv("SR_TWIN_FILES");
        s_init = 1;
        if (out && *out) {
            s_log = fopen(out, "w");
        }
    }
    if (s_log) {
        fprintf(s_log, "%s %d %s\n", mode, fp != NULL, path);
        fflush(s_log);
    }
    return fp;
}
