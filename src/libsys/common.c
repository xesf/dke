#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h> // memcpy

#include "common.h"


// i32 total_memory_used = 0;


void* memory_alloc(i32 size) {
    void* ptr = (void *)malloc(size);
    // total_memory_used += size; // TODO use hash table instead
    // #ifdef MEM_DEBUG
    // print("memory_alloc(%d) = %p (total: %d)\n", size, ptr, total_memory_used);
    // #endif
    return ptr;
}

void* memory_calloc(i32 size) {
    void* ptr = (void *)calloc(1, size);
    // total_memory_used += size; // TODO use hash table instead
    // #ifdef MEM_DEBUG
    // print("memory_alloc(%d) = %p (total: %d)\n", size, ptr, total_memory_used);
    // #endif
    return ptr;
}

void memory_free(void* ptr) {
    // total_memory_used += sizeof(ptr); // TODO use hash table instead
    free(ptr);
}

void memory_copy(void* dest, void* src, i32 size) {
    memcpy(dest, src, size);
}

void array_init(array_s *array, i32 capacity) {
    array->data = memory_alloc(capacity);
    array->size = 0;
    array->capacity = capacity;
};

void array_release(array_s *array) {
    memory_free(array->data);
};

void array_push(array_s *array, void* item) {
    void *dest = realloc(array->data, array->size + sizeof(item));
    if (dest) {
        array->data = dest;
        array->size += sizeof(item);
    }
};

i32 abs(i32 value) {
    return value < 0 ? -value : value;
}

f32 f32_abs(f32 value) {
    return value < 0.0 ? -value : value;
}

void swap(i32 *a, i32 *b) {
    i32 temp = *b;
    *b = *a;
    *a = temp;
}

void swap_u8(u8 *a, u8 *b) {
    u8 temp = *b;
    *b = *a;
    *a = temp;
}

f32 min(f32 a, f32 b) {
    return a < b ? a : b;
}

f32 max(f32 a, f32 b) {
    return a > b ? a : b;
}

i32 min_3(i32 a, i32 b, i32 c) {
    return min(min(a, b), c);
}

i32 max_3(i32 a, i32 b, i32 c) {
    return max(max(a, b), c);
}
