#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "file_system.h"
#include "common.h"

const c8* ls_get_base_path() {
#ifdef PLATFORM_VITA
    return "ux0:data/dke";             /* the game data is copied here */
#elif defined(__PSP__)
    static c8 dir[256];                /* the folder of EBOOT.PBP */
    return getcwd(dir, sizeof(dir)) ? dir : ".";
#else
    return getcwd(NULL, 0);
#endif
}

static c8 s_base[400], s_overlay[400];

void ls_set_overlay(const c8 *base, const c8 *dir) {
    snprintf(s_base, sizeof(s_base), "%s", base ? base : "");
    snprintf(s_overlay, sizeof(s_overlay), "%s", base && dir ? dir : "");
}

static const c8 *overlaid(const c8 *path, c8 *buf, size_t cap) {
    size_t n = strlen(s_base);
    struct stat st;
    if (!s_overlay[0] || strncmp(path, s_base, n) || path[n] != '/') return path;
    if (snprintf(buf, cap, "%s%s", s_overlay, path + n) >= (i32)cap) return path;
    return stat(buf, &st) == 0 ? buf : path;
}

bool ls_exists(const c8* path) {
    struct stat buffer;
    c8 over[768];
    path = overlaid(path, over, sizeof(over));
    return (stat(path, &buffer) == 0);
}

i32 ls_get_filesize(const c8* path) {
    struct stat buffer;
    if (stat(path, &buffer) != 0) return -1;
    return (i32)buffer.st_size;
}

FILE* ls_open(const c8* path, const c8* mode) {
    c8 over[768];
    if (mode[0] == 'r') path = overlaid(path, over, sizeof(over));
    return fopen(path, mode);
}

void ls_close(FILE* file) {
    fclose(file);
}

void ls_seek(FILE* file, i32 offset, i32 origin) {
    fseek(file, offset, origin);
}

// read number of bytes
void ls_read_buffer(FILE* file, void* buffer, i32 size) {
    fread(buffer, size, 1, file);
}

c8* ls_resolve_path(const c8 *base_path, const c8 *vpath, c8 *dst, i32 dst_size) {
    if (!vpath || !dst || dst_size <= 0) return NULL;

    /* Absolute host path — pass through. */
    if (vpath[0] == '/' || vpath[0] == '\\') {
        if ((i32)strlen(vpath) >= dst_size) return NULL;
        strcpy(dst, vpath);
        return dst;
    }

    /* LIBSYS virtual path form: "<VOL>:><ROOT>><rest>".
     * In the original, game_path is "HDISK:>EARTH>" and file loads concatenate
     * it with a relative path. In the port, base_path is already the game root
     * directory on the host, so strip both the volume AND the root component. */
    const c8 *p = vpath;
    const c8 *colon = strchr(vpath, ':');
    if (colon && colon[1] == '>') {
        p = colon + 2;
        /* Skip one more '>' separated component ("EARTH>"). */
        const c8 *next = strchr(p, '>');
        if (next) p = next + 1;
    }

    /* Emit base_path + '/' + translated path (with '>' -> '/'). */
    const c8 *base = base_path ? base_path : ".";
    i32 n = snprintf(dst, dst_size, "%s/%s", base, p);
    if (n < 0 || n >= dst_size) return NULL;

    /* Translate '>' -> '/' in the appended portion only. */
    i32 base_len = (i32)strlen(base) + 1; /* + '/' */
    for (i32 i = base_len; i < n; i++) {
        if (dst[i] == '>') dst[i] = '/';
    }
    return dst;
}

u8 ls_read_i8(FILE* file) {
    return fgetc(file);
}

u16 ls_read_i16(FILE* file) {
    u16 value = 0;
    value |= fgetc(file);
    value |= fgetc(file) << 8;
    return value;
}

u32 ls_read_i32(FILE* file) {
    u32 value = 0;
    value |= fgetc(file);
    value |= fgetc(file) << 8;
    value |= fgetc(file) << 16;
    value |= fgetc(file) << 24;
    return value;
}

i8 ls_read_u8(FILE* file) {
    return (i8)ls_read_i8(file);
}

i16 ls_read_u16(FILE* file) {
    return (i16)ls_read_i16(file);
}

i32 ls_read_u32(FILE* file) {
    return (i32)ls_read_i32(file);
}
