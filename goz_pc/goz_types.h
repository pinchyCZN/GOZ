/*
 * OURS. The port's integer types (CLAUDE.md rule 14), identical to
 * Gearlynx's src/types.h. byte/ushort are Ghidra's names, kept until
 * the code using them is converted.
 */
#ifndef GOZ_TYPES_H
#define GOZ_TYPES_H

#include <stdint.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef int16_t s16;
typedef uint32_t u32;
typedef int32_t s32;

typedef u8 byte;
typedef u16 ushort;

#endif /* GOZ_TYPES_H */
