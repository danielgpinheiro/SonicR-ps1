#ifndef SIZECHECK_GETOPT_H
#define SIZECHECK_GETOPT_H
struct option { const char *name; int has_arg; int *flag; int val; };
extern char *optarg; extern int optind;
int getopt_long(int, char *const *, const char *, const struct option *, int *);
#define no_argument 0
#define required_argument 1
#endif
