#include "std/memory.h"
#include "std/error.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// Arena allocator implementation details from:
// https://www.gingerbill.org/article/2019/02/08/memory-allocation-strategies-002/

// By what multiple is an arena grown on a reallocation?
#define EXPANSION_FACTOR 2

#define align_forward(size) std_align_forward((size), ARENA_ALIGN)

#define STRINGIFY(x) #x
#define TO_STRING(x) STRINGIFY(x)

typedef enum internal_flags {
  IS_ALLOCATED = 1 << 0, // Whether this arena's backing memory is valid.
  IS_STACK = 1 << 1,     // Whether this arena's backing memory is on the stack.
} internal_flags;

// A single dynamic memory expansion page for an arena.
// The structure is metadata stored on the first few bytes of
// its underlying memory.
typedef struct mem_page {
  alignas(ARENA_ALIGN) size_t size; // The memory page size.
  size_t offset;                    // Current offset in memory page.
  struct mem_page *next_page;       // Optional next memory page.
                                    // [NULL] if doesn't exist.
  byte *memory;                     // Backing memory.
} mem_page;

#define BASE_MEM_PAGE_OFFSET                                                   \
  (sizeof(mem_page) + align_forward(sizeof(mem_page)))

struct std_arena {
  alignas(ARENA_ALIGN) size_t size; // Arena size.
  enum std_arena_flags flags;       // Set arena flags.
  enum internal_flags iflags;       // Set internal arena flags.
  mem_page *first_page;             // Backing memory page.
  mem_page *cur_page;               // Page in use.
};

static_assert(ARENA_META_SIZE == sizeof(std_arena) + sizeof(mem_page),
              "Incorrectly defined ARENA_META_SIZE: Should not be " TO_STRING(
                  ARENA_META_SIZE));
static_assert(alignof(std_arena) == ARENA_ALIGN);
static_assert(alignof(mem_page) == ARENA_ALIGN);

// Returns true iff the allocation succeeded.
// Doesn't allocate if size is 0, to allow for 0-size arena creations.
static bool alloc_mem_page(mem_page **page, size_t size) {
  if (size == 0) {
    *page = nullptr;
    return true;
  }

  size_t page_size = BASE_MEM_PAGE_OFFSET + size + align_forward(size);
  byte *backing_memory = malloc(page_size);

  if (backing_memory == nullptr) {
    return false;
  }

  mem_page *new_page = (mem_page *)backing_memory;
  new_page->size = page_size;
  new_page->offset = BASE_MEM_PAGE_OFFSET;
  new_page->next_page = nullptr;
  new_page->memory = backing_memory;
  *page = new_page;

  return true;
}

std_arena *std_arena_create(size_t size, std_arena_flags flags) {
  std_arena *arena = malloc(sizeof(std_arena));
  bool panic_on_alloc_fail = !(flags & ARENA_CONT_ON_ALLOC_FAIL);

  if (arena == nullptr) {
    if (panic_on_alloc_fail)
      std_panic("Unable to allocate space for arena");
    else
      return nullptr;
  }

  arena->flags = flags;

  if (panic_on_alloc_fail && !alloc_mem_page(&arena->first_page, size)) {
    free(arena);
    std_panic("Unable to allocate space for arena");
  }

  arena->size = arena->first_page ? arena->first_page->size : 0;
  arena->cur_page = arena->first_page;
  arena->iflags = IS_ALLOCATED;

  return arena;
}

std_arena *std_arena_create_s(void *memory, size_t size,
                              std_arena_flags flags) {
  std_nonnull(memory);
  std_assert(size > ARENA_META_SIZE,
             "arena size must be able to contain an arena object (more than "
             "%zu bytes)",
             ARENA_META_SIZE);

  size_t backing_memory_size = size - sizeof(std_arena) - sizeof(mem_page);

  std_arena *arena = (std_arena *)memory;
  arena->size = backing_memory_size;
  arena->flags = flags;
  arena->first_page = (mem_page *)((byte *)memory + sizeof(std_arena));

  arena->first_page->size = backing_memory_size;
  arena->first_page->offset = BASE_MEM_PAGE_OFFSET;
  arena->first_page->next_page = nullptr;

  // This won't be freed, so we're good to not point to the start of
  // the allocated memory. We keep the offset the same with dynamic
  // arenas to avoid special cases when cleaning arenas.
  arena->first_page->memory = (byte *)memory + sizeof(std_arena);

  arena->cur_page = arena->first_page;
  arena->iflags = IS_STACK | IS_ALLOCATED;

  return arena;
}

void std_arena_destroy(std_arena *arena) {
  if (!(arena->iflags & IS_ALLOCATED)) {
    return;
  }

  arena->iflags &= ~IS_ALLOCATED;

  if (arena->iflags & IS_STACK) {
    return;
  }

  mem_page *cur_page = arena->first_page;
  while (cur_page != nullptr) {
    mem_page *next_page = cur_page->next_page;
    free(cur_page->memory);
    cur_page = next_page;
  }

  free(arena);
}

// Allocates a new memory page. Returns true on success.
static bool resize(std_arena *arena, size_t min_size) {
  std_assert(!(arena->flags & ARENA_STOP_RESIZE),
             "Attempted to resize invalid arena");
  std_assert(!(arena->iflags & IS_STACK),
             "Attempted to resize externally-managed arena");
  std_assert(arena->iflags & IS_ALLOCATED,
             "Attempted to resize unallocated arena");

  mem_page *page = arena->cur_page;

  // Use next existing allocated page if it exists.
  if (page != nullptr && page->next_page != nullptr) {
    arena->cur_page = page->next_page;
    arena->cur_page->offset = BASE_MEM_PAGE_OFFSET; // Clean page for new memory
    return true;
  }

  // Create new page of EXPANSION_FACTOR size allocation.
  size_t cur_size = page != nullptr ? page->size : 1;
  size_t new_page_size = cur_size * EXPANSION_FACTOR;
  while (new_page_size <= min_size) { // Ensure page has space for allocation
    new_page_size *= EXPANSION_FACTOR;
  }
  new_page_size += align_forward(new_page_size);

  mem_page *new_page;
  std_assert(new_page_size > 0, "Attempted to resize to a 0-page size");
  if (!alloc_mem_page(&new_page, new_page_size)) {
    return false;
  }

  if (arena->cur_page == nullptr) { // 0-set arena
    std_assert(arena->first_page == nullptr, "Invalid page setup");
    arena->cur_page = new_page;
    arena->first_page = new_page;
  } else {
    arena->cur_page->next_page = new_page;
    arena->cur_page = new_page;
  }
  arena->size += new_page->size;

  return true;
}

void *std_arena_alloc(std_arena *arena, size_t size) {
  std_assert(arena->iflags & IS_ALLOCATED, "Arena must be allocated");

  size_t alloc_amt = align_forward(size) + size;

  // Resize if necessary and allowed
  mem_page *page = arena->cur_page;
  if (page == nullptr || page->size < alloc_amt + page->offset) {
    bool stop_resize =
        arena->flags & ARENA_STOP_RESIZE || arena->iflags & IS_STACK;
    bool panic_on_alloc_fail = !(arena->flags & ARENA_CONT_ON_ALLOC_FAIL);

    if (stop_resize || !resize(arena, alloc_amt)) {
      if (panic_on_alloc_fail)
        std_panic("Failed to allocate %zu bytes", size);

      return nullptr;
    }
  }

  // Allocate pointer
  page = arena->cur_page; // Cur page may have changed on resize
  void *data = page->memory + page->offset;
  page->offset += size + align_forward(size);

  return data;
}

void std_arena_clean(std_arena *arena) {
  std_assert(arena->iflags & IS_ALLOCATED, "Arena must be allocated");
  arena->cur_page = arena->first_page;
  arena->cur_page->offset = BASE_MEM_PAGE_OFFSET;
}

bool std_arena_is_allocated(std_arena *arena) {
  return arena->iflags & IS_ALLOCATED;
}

size_t std_arena_size(std_arena *arena) {
  std_assert(arena->iflags & IS_ALLOCATED, "Arena must be allocated");
  return arena->size;
}

void std_unsafe_memcpy(void *restrict dst, const void *restrict src, size_t amt) {
  memcpy(dst, src, amt);
}

void std_memset(void *buf, byte c, size_t len) { memset(buf, c, len); }

int std_unsafe_memcmp(const void *a, const void *b, size_t size) {
  return memcmp(a, b, size);
}

void std_ptr_cpy(std_szptr dst, std_szptr src) {
  std_assert(dst.size >= src.size,
             "Destinataion too small to store copied pointer");
  std_unsafe_memcpy(dst.raw, src.raw, src.size);
}

void std_ptr_set(std_szptr buf, byte c) { std_memset(buf.raw, c, buf.size); }

int std_ptr_cmp(std_szptr a, std_szptr b) {
  if (a.size != b.size)
    return a.size - b.size;

  return std_unsafe_memcmp(a.raw, b.raw, a.size);
}

std_szptr std_arena_ptr_alloc(std_arena *arena, size_t size) {
  void *raw = std_arena_alloc(arena, size);
  return std_ptr(raw, size);
}
