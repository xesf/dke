#pragma once

#include "common.h"

const c8* ls_get_base_path();
bool ls_exists(const char* path);
i32 ls_get_filesize(const char* path);

/* Port: while `dir` is set, ls_open (reading) and ls_exists take a file of
 * the game folder `base` from there when it has it. NULL turns it off. */
void ls_set_overlay(const c8 *base, const c8 *dir);

FILE* ls_open(const char* path, const char* mode);
void ls_close(FILE* file);
void ls_seek(FILE* file, i32 offset, i32 origin);

void ls_read_buffer(FILE* file, void* buffer, i32 size);

/*
 * Translate LIBSYS virtual path (e.g. "HDISK:>EARTH>sc>SC08.CRH")
 * into a host filesystem path relative to base_path.
 *   "HDISK:>" prefix is stripped.
 *   ">" separators become "/".
 *   Non-virtual paths pass through with base_path prefix (if not absolute).
 * Returns dst on success, NULL on overflow.
 */
c8* ls_resolve_path(const c8 *base_path, const c8 *vpath, c8 *dst, i32 dst_size);

u8 ls_read_i8(FILE* file);
u16 ls_read_i16(FILE* file);
u32 ls_read_i32(FILE* file);

i8 ls_read_u8(FILE* file);
i16 ls_read_u16(FILE* file);
i32 ls_read_u32(FILE* file);
