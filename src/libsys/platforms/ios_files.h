#ifndef LIBSYS_IOS_FILES_H
#define LIBSYS_IOS_FILES_H

/* Included before every engine source of the iOS build (-include): an iPhone's
 * file system tells capitals apart, the game's file names do not. ios.m has
 * the functions; the simulator would do without. */

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

FILE *ios_fopen(const char *path, const char *mode);
int   ios_stat(const char *path, struct stat *st);
int   ios_access(const char *path, int mode);

#ifndef IOS_FILES_IMPL
#define fopen(p, m)  ios_fopen(p, m)
#define stat(p, s)   ios_stat(p, s)
#define access(p, m) ios_access(p, m)
#endif

#endif /* LIBSYS_IOS_FILES_H */
