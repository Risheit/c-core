#ifndef STD_MEMORY_H
#define STD_MEMORY_H

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Convenience type of the smallest possible representation of data on a
 * machine. This is a minimum of one byte, but may be greater on some machines.
 */
typedef uint_least8_t byte;

/** Wrappers */

/**
 * Copies [src] into [dst] with semantics of [memcpy]. Fails if [dst] and [src]
 * are not the same type.
 */
#define std_memcpy(dst, src, amt)                                              \
  static_assert(                                                               \
      _Generic(typeof_unqual(*(dst)), typeof_unqual(*(src)): 1, default: 0),   \
      "dst and src must be same type");                                        \
  std_unsafe_memcpy(dst, src, amt)

/**
 * Standard libary memcpy. Use [std_memcpy] for type checking.
 */
void std_unsafe_memcpy(void *restrict dst, const void *restrict src,
                       size_t amt);

/**
 * Runs the [memset] standard library function.
 */
void std_memset(void *buf, byte c, size_t len);

/**
 * Runs the [memcmp] standard library function. Returns 0 if [a] and [b] are
 * equal, a positive integer if [a] > [b], and a negative integer if [b] > [a].
 */
#define std_memcmp(a, b, amt)                                                  \
  static_assert(                                                               \
      _Generic(typeof_unqual(*(a)), typeof_unqual(*(b)): 1, default: 0),       \
      "a and b must be same type");                                            \
  std_unsafe_memcmp(a, b, amt)

/**
 * Standard library memcmp. Use [std_memcmp] for type checking.
 */
[[nodiscard]]
int std_unsafe_memcmp(const void *a, const void *b, size_t size);

/** Sized pointers */

/**
 * Sized void pointer type. Sized pointers are internally immutable
 * after creation, and should be recreated instead of modified.
 */
typedef struct std_sized_ptr {
  void *const raw;   // Raw data
  const size_t size; // The total size the pointer occupies in bytes
} std_szptr;

/**
 * Returns a new sized pointer at [ptr] of size [size].
 */
[[nodiscard]]
static inline std_szptr std_ptr(void *const ptr, size_t size) {
  return (std_szptr){.raw = ptr, .size = size};
}

/**
 * Returns a null sized pointer.
 */
[[nodiscard]]
static inline std_szptr std_nullptr() {
  return (std_szptr){.raw = nullptr, .size = 0};
}

/**
 * Copies the values of [src] into [dst]. This function is undefined if
 * [dst] and [src] share the same address space. [dst] must have a size
 * greater or equal to [src].
 */
void std_ptr_cpy(std_szptr dst, std_szptr src);

/**
 * sets all bytes of [buf] to the character [c].
 */
void std_ptr_set(std_szptr buf, byte c);

/**
 * compares [a] and [b]. returns 0 if [a] and [b] are equal, a positive
 * integer if [a] > [b], and a negative integer if [b] > [a].
 */
[[nodiscard]]
int std_ptr_cmp(std_szptr a, std_szptr b);

/** Arenas */

#ifndef ARENA_ALIGN

/**
 * Default memory alignment. Can be overridden by defining [ARENA_ALIGN]
 * before including [memory.h]
 */
#define ARENA_ALIGN alignof(max_align_t)
#endif

#define std_align_forward(size, align)                                         \
  (((align) - ((size) % (align))) % (align))

/**
 * Metadata needed for an arena.
 */
#define ARENA_META_SIZE ((size_t)64)

typedef enum std_arena_flags {
  ARENA_STOP_RESIZE = 1 << 0,        // Stops this arena's backing memory
                                     // should not be resized. This means
                                     // nothing for arenas with externally
                                     // managed backing memory.
  ARENA_CONT_ON_ALLOC_FAIL = 1 << 1, // Stops this arena from panicking if
                                     // there is not enough memory to allocate
                                     // a pointer. A NULL pointer is returned
                                     // instead.
} std_arena_flags;

/**
 * Memory storage type. Arenas store large chunks of contiguous memory, and
 * allow for smaller allocations within using [arena_alloc]. Memory allocated
 * within an arena is guaranteed to exist for the lifetime of that arena. Blocks
 * of memory cannot be individually freed, though an arena can be cleaned for
 * reuse using [arena_clean] or freed entirely using [arena_destroy].
 *
 * [std_arena] is single-threaded. Sharing an arena between multiple threads
 * can cause race conditions. Currently, no multi-thread support for arenas
 * exists.
 */
typedef struct std_arena std_arena;

/**
 * Initializes an arena of initial size [size] bytes with [flags] flags. If
 * the allocation of an arena's backing memory or allocation of the arena itself
 * fails, then this function panics, unless [CONTINUE_ON_ALLOC_FAILURE] is
 * set, in which case it defines the arena's memory as unallocated, or
 * returns [NULL], respectively.
 *
 * Remarks:
 *
 * * Dynamically allocated arenas will allocate ARENA_META_SIZE more than is
 * specified in [size] internally, for arena metadata.
 *
 * * Each new resizing grows the backing memory roughly by a multiplicative
 * factor. As such, the number of resizes of an arena can be minimized by
 * providing a larger initial backing memory size.
 *
 * * By default, memory allocated in an arena is aligned to [max_align_t]. When
 * backing memory is not aligned to arena alignment, the arena may not be able
 * to access the entire memory. For example: assume an alignment of 8 bytes, and
 * a backing memory of 7 bytes. If we attempt to allocate 3 bytes then 4, the
 * second allocation will fail, as the arena will add 5 bytes of padding to the
 * 3 byte allocation. Contrast this with a single 7-byte allocation, which will
 * succeed.
 *
 * Alignment can be overridden by defining [ARENA_ALIGN] to a custom value
 * before including [memory.h].
 */
[[nodiscard]]
std_arena *std_arena_create(size_t size, enum std_arena_flags flags);

/**
 * Macro create a simple dynamic arena with no immediately allocated memory.
 * The initial page size of the arena will be determined by our first
 * allocation, allowing for less page waste.
 */
[[nodiscard]]
static inline std_arena *std_dyn_arena() {
  return std_arena_create(0, 0);
}

/**
 * Initializes the arena [arena] with [size] bytes and [flags] flags,
 * associated with the backing memory [memory]. If the backing memory
 * [memory] and [size] is not greater than [ARENA_META_SIZE], or [memory] is
 * invalid, the function's behaviour is undefined.
 *
 * When creating an arena this way, it is assumed that [memory] and the
 * [arena] pointer are managed externally to the arena structure, and
 * reallocations and automatic memory freeing is prevented. Consider using
 * this function instead of [arena_create] when providing backing memory that
 * is freed automatically, such as a stack-allocated memory buffer.
 *
 * The returned arena pointer is also located in this memory, and is
 * destroyed when [memory] is destroyed.
 *
 * Arenas with externally-managed buffers cannot be resized.
 */
std_arena *std_arena_create_s(void *memory, size_t size,
                              enum std_arena_flags flags);

/**
 * Frees memory allocated by an arena and sets its [is_allocated] flag to
 * [false]. Accessing an arena pointer after calling [arena_delete] is
 * undefined behaviour. Does nothing if the arena is already unallocated.
 * Does nothing but mark the arena memory as unallocated if the backing
 * memory is externally managed.
 *
 * Remarks:
 *
 * * Destroys are O(# of resizes performed) in performance.
 */
void std_arena_destroy(std_arena *arena);

/**
 * Macro that automatically destroys an arena defined as [name] and initialized
 * with [create_expr] after the end of scope.
 *
 * Example:
 *  std_with_arena(arena, std_dyn_arena()) { ... }
 * Note: The scope is skipped if [create_expr] evaluates to nullptr.
 */
#define std_with_arena(name, create_expr)                                      \
  for (std_arena *name = (create_expr); name != nullptr;                       \
       std_arena_destroy(name), name = nullptr)

/**
 * Exits a scope early and automatically cleans up.
 */
#define exit_scope continue

/**
 * Allocate a pointer of [size] bytes within the arena. If allocation fails,
 * this function panics, unless [CONTINUE_ON_ALLOC_FAILURE] is set, in which
 * case it returns [NULL].
 *
 * By default, if a pointer allocation would cause the arena to run out of
 * space, this function reallocates more space to the arena. If
 * [ARENA_STOP_RESIZE] is set or the arena is allocated on using
 * [arena_create_s], then if the arena would resize memory, this function
 * fails (and maybe panics) instead. If an arena memory resizing occurs and
 * fails during this call and [CONTINUE_ON_ALLOC_FAILURE] is set, the arena
 * does not panic, and the function returns [NULL].
 */
[[nodiscard]]
void *std_arena_alloc(std_arena *arena, size_t size);

/**
 * Returns a sized pointer of [size] allocated in [arena] with the semantics of
 * [std_arena_alloc].
 */
[[nodiscard]]
std_szptr std_arena_ptr_alloc(std_arena *arena, size_t size);

/**
 * De-allocates all memory initialized within an arena, allowing
 * re-allocation of previously allocated memory. Accessing any previous
 * memory allocated within an arena after calling [arena_clean] is undefined
 * behaviour.
 *
 * Remarks:
 *
 * * Cleans are O(1) in performance.
 *
 * * Cleans do not reset dynamically expanded arenas to their original size.
 * Additional memory allocated by the arena will remain allocated until the
 * arena is destroyed.
 */
void std_arena_clean(std_arena *arena);

/**
 * Returns [true] if the backing memory for this arena is correctly
 * allocated, and [false] otherwise.
 */
[[nodiscard]]
bool std_arena_is_allocated(std_arena *arena);

size_t std_arena_size(std_arena *arena);

#endif // STD_MEMORY_H
