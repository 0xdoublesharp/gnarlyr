#pragma once

#include "formal.h"
#include "theme_pack.h"

#define FORMAL_CONTRACT_theme_pack_crc                                                             \
    __CPROVER_requires(length <= FORMAL_OBJECT_LIMIT && __CPROVER_is_fresh(bytes, length))         \
        __CPROVER_assigns()

#define FORMAL_LOOP_theme_pack_crc_0                                                               \
    __CPROVER_assigns(index, crc) __CPROVER_loop_invariant(index <= length)                        \
        __CPROVER_decreases(length - index)

#define FORMAL_CONTRACT_zeroes                                                                     \
    __CPROVER_requires(length <= FORMAL_OBJECT_LIMIT && __CPROVER_is_fresh(bytes, length))         \
        __CPROVER_assigns()                                                                        \
            __CPROVER_ensures(!__CPROVER_return_value || length == 0 || bytes[length - 1] == 0)

#define FORMAL_LOOP_zeroes_0                                                                       \
    __CPROVER_assigns(at)                                                                          \
        __CPROVER_loop_invariant(at <= length && (at == 0 || bytes[at - 1] == 0))                  \
            __CPROVER_decreases(length - at)

#define FORMAL_CONTRACT_text_valid                                                                 \
    __CPROVER_requires(length >= 1 && length <= FORMAL_OBJECT_LIMIT)                               \
        __CPROVER_requires(__CPROVER_is_fresh(bytes, length)) __CPROVER_assigns()                  \
            __CPROVER_ensures(!__CPROVER_return_value || bytes[length - 1] == 0)

#define FORMAL_LOOP_text_valid_0                                                                   \
    __CPROVER_assigns(end) __CPROVER_loop_invariant(end <= length) __CPROVER_decreases(length - end)

#define FORMAL_LOOP_text_valid_1                                                                   \
    __CPROVER_assigns(cursor) __CPROVER_loop_invariant(                                            \
        __CPROVER_same_object(cursor, bytes) &&                                                    \
        __CPROVER_POINTER_OFFSET(cursor) >= __CPROVER_POINTER_OFFSET(bytes) &&                     \
        __CPROVER_POINTER_OFFSET(cursor) <= __CPROVER_POINTER_OFFSET(bytes) + end)                 \
        __CPROVER_decreases((int64_t)__CPROVER_POINTER_OFFSET(bytes) + end -                       \
                            (int64_t)__CPROVER_POINTER_OFFSET(cursor))

#define FORMAL_CONTRACT_url_valid                                                                  \
    __CPROVER_requires(__CPROVER_is_fresh(bytes, 128)) __CPROVER_assigns()

#define FORMAL_CONTRACT_version_valid                                                              \
    __CPROVER_requires(__CPROVER_is_fresh(bytes, 32) && bytes[31] == 0) __CPROVER_assigns()

#define FORMAL_CONTRACT_header_valid                                                               \
    __CPROVER_requires(__CPROVER_is_fresh(bytes, THEME_PACK_HEADER_BYTES)) __CPROVER_assigns()     \
        __CPROVER_ensures(!__CPROVER_return_value ||                                               \
                          (bytes[19] <= THEME_PACK_MAX_ASSETS && bytes[36 + 31] == 0 &&            \
                           bytes[100 + 31] == 0 && store_get32(bytes + 8) == size &&               \
                           (store_get16(bytes + 492) == 0 ||                                       \
                            store_get16(bytes + 492) == THEME_PACK_SIGNATURE_BYTES)))

#define FORMAL_THEME_CHECK                                                                         \
    __CPROVER_requires(__CPROVER_is_fresh(check, sizeof(ThemeCheck)))                              \
        __CPROVER_requires(source.read == formal_card_read) __CPROVER_requires(                    \
            check->end >= THEME_PACK_HEADER_BYTES && check->end <= THEME_PACK_MAX_BYTES)

#define FORMAL_THEME_ASSET                                                                         \
    (check->current.height > 0 && check->current.height <= 480 && check->current.width > 0 &&      \
     check->current.width <= 480 && check->current.entries <= ART_PALETTE_MAX &&                   \
     check->current.offset <= check->end &&                                                        \
     check->current.bytes <= check->end - check->current.offset)

#define FORMAL_THEME_CURSOR                                                                        \
    (check->asset <= check->count && check->count <= THEME_PACK_MAX_ASSETS &&                      \
     (check->row == 0 ||                                                                           \
      (check->asset < check->count && check->row < check->current.height && FORMAL_THEME_ASSET)))

#define FORMAL_CONTRACT_crc_block                                                                  \
    FORMAL_THEME_CHECK                                                                             \
    __CPROVER_requires(check->offset < check->end) __CPROVER_assigns(check->offset, check->crc)    \
        __CPROVER_ensures(!__CPROVER_return_value ||                                               \
                          (check->offset > __CPROVER_old(check->offset) &&                         \
                           check->offset <= check->end &&                                          \
                           check->offset <= __CPROVER_old(check->offset) + 2048))

#define FORMAL_LOOP_head_valid_0                                                                   \
    __CPROVER_assigns(index) __CPROVER_loop_invariant(index <= (nibbles > 0 ? asset->alpha : 0u))  \
        __CPROVER_decreases((nibbles > 0 ? asset->alpha : 0u) - index)

#define FORMAL_CONTRACT_check_rows                                                                 \
    FORMAL_THEME_CHECK                                                                             \
    __CPROVER_requires(FORMAL_THEME_CURSOR && check->asset < check->count)                         \
        __CPROVER_assigns(check->current, check->row, check->asset) __CPROVER_ensures(             \
            !__CPROVER_return_value ||                                                             \
            (FORMAL_THEME_ASSET && FORMAL_THEME_CURSOR &&                                          \
             ((check->asset == __CPROVER_old(check->asset) &&                                      \
               check->row == __CPROVER_old(check->row) + 16) ||                                    \
              (check->asset == __CPROVER_old(check->asset) + 1 && check->row == 0))))

#define FORMAL_CONTRACT_theme_pack_continue                                                        \
    FORMAL_THEME_CHECK                                                                             \
    __CPROVER_requires(check->offset <= check->end && FORMAL_THEME_CURSOR) __CPROVER_requires(     \
        check->signature == 0 || check->signature == THEME_PACK_SIGNATURE_BYTES)                   \
        __CPROVER_assigns(check->offset, check->crc, check->asset, check->row, check->current,     \
                          check->verified)                                                         \
            __CPROVER_ensures(__CPROVER_return_value == THEME_CHECK_FAILED ||                      \
                              (FORMAL_THEME_CURSOR && check->offset <= check->end &&               \
                               check->offset <= __CPROVER_old(check->offset) + 8192 &&             \
                               check->asset <= __CPROVER_old(check->asset) + 2 &&                  \
                               check->row <= __CPROVER_old(check->row) + 32))                      \
                __CPROVER_ensures(__CPROVER_return_value != THEME_CHECK_MORE ||                    \
                                  check->offset > __CPROVER_old(check->offset) ||                  \
                                  check->asset > __CPROVER_old(check->asset) ||                    \
                                  check->row > __CPROVER_old(check->row))                          \
                    __CPROVER_ensures(__CPROVER_return_value != THEME_CHECK_VALID ||               \
                                      (check->offset == check->end &&                              \
                                       check->asset == check->count && check->row == 0))

#define FORMAL_CONTRACT_decode_palette                                                             \
    __CPROVER_requires(__CPROVER_is_fresh(pack, sizeof(ThemePack)))                                \
        __CPROVER_requires(__CPROVER_is_fresh(header, THEME_PACK_HEADER_BYTES))                    \
            __CPROVER_assigns(pack->palette, pack->low_contrast)
