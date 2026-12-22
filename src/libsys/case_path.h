#ifndef LIBSYS_CASE_PATH_H
#define LIBSYS_CASE_PATH_H

/*
 * case_path.h — file names whatever their case, for the systems that care
 * (Linux, iOS devices). The includer defines CASE_ACCESS and CASE_OPENDIR as
 * the C library's own access and opendir, which it has wrapped.
 *
 * A path that does not exist as written is looked up again one part at a
 * time, ignoring case. A part that does not exist in any case (a file about
 * to be written) is kept as written.
 */

#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static const char *case_fix(const char *in, char *out, size_t cap) {
    if (!in || !in[0] || CASE_ACCESS(in, F_OK) == 0 || strlen(in) >= cap) return in;
    size_t n = 0;
    const char *p = in;
    if (*p == '/') { out[n++] = '/'; while (*p == '/') p++; }
    out[n] = 0;
    while (*p) {
        const char *e = strchr(p, '/');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char part[256];
        if (len >= sizeof(part)) return in;
        memcpy(part, p, len);
        part[len] = 0;
        if (n + len + 2 >= cap) return in;
        size_t at = n;
        memcpy(out + n, part, len + 1);
        if (CASE_ACCESS(out, F_OK) != 0) {
            out[at] = 0;
            DIR *d = CASE_OPENDIR(at ? out : ".");
            if (d) {
                struct dirent *de;
                while ((de = readdir(d)))
                    if (strcasecmp(de->d_name, part) == 0) { memcpy(part, de->d_name, len + 1); break; }
                closedir(d);
            }
            memcpy(out + at, part, len + 1);
        }
        n = at + len;
        p += len;
        if (*p == '/') { out[n++] = '/'; out[n] = 0; while (*p == '/') p++; }
    }
    return out;
}

#endif /* LIBSYS_CASE_PATH_H */
