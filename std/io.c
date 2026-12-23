#include "std/io.h"
#include "std/error.h"
#include "std/memory.h"
#include "std/strings.h"
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct std_file {
  FILE *handle;
  std_string_view name;
  int err;
  bool active;
} std_file;

#define RAW(file) (file).handle
#define ACTIVE(file) std_assert((file).active, #file " should be active")

static const char *fopen_string(std_fopen_state state, bool dont_overwrite) {
  switch (state) {
  case FOPEN_READ:
    return "r";
  case FOPEN_READPL:
    return "r+";
  case FOPEN_WRITE:
    return dont_overwrite ? "wx" : "w";
  case FOPEN_WRITEPL:
    return dont_overwrite ? "wx+" : "w+";
  case FOPEN_APPEND:
    return "a";
  case FOPEN_APPENDPL:
    return "a+";
  }
}

std_file *std_file_open(std_arena *arena, std_string name,
                        std_fopen_state state, std_fopen_flags flags) {
  std_file *file = std_arena_alloc(arena, sizeof(std_file));
  if (!file) {
    return nullptr;
  }

  std_with_arena(working_memory, std_arena_create((PATH_MAX + 1) * sizeof(char),
                                                  ARENA_STOP_RESIZE)) {
    file->handle = fopen(std_str_sbuf(working_memory, name),
                         fopen_string(state, flags & FOPEN_NO_OVERWRITE));
  }
  file->err = 0;
  file->active = true;
  file->name = name;

  // Failed to open file.
  if (!RAW(*file)) {
    file->err = errno;
    file->active = false;
  }
  return file;
}

std_file *std_file_temp(std_arena *arena) {
  std_file *file = std_arena_alloc(arena, sizeof(std_file));
  file->handle = tmpfile();
  file->err = 0;
  file->active = true;
  file->name = str("temp");

  // Failed to open file.
  if (!RAW(*file)) {
    file->err = errno;
    file->active = false;
  }

  return file;
}

void std_file_close(std_file *file) {
  std_nonnull(file);
  ACTIVE(*file);

  int ret = fclose(file->handle);
  if (ret != 0) {
    file->err = errno;
  }
  file->active = false;
}

std_string std_file_read_line(std_arena *arena, std_file *file) {
  std_nonnull(arena);
  std_nonnull(file);
  ACTIVE(*file);

  size_t len;
  char *line = fgetln(file->handle, &len);

  // Failed to read line
  if (feof(RAW(*file))) { // EOF reached
    file->err = FERR_EOF;
    if (line == NULL) {
      return std_str_empty();
    }
  } else if (ferror(RAW(*file))) { // Error reached
    file->err = errno;
    if (line == NULL) {
      return std_str_bad_ped(STERR_READ);
    }
  }

  return std_str_create(arena, line);
}

std_szptr std_file_read(std_file *file, std_arena *arena, size_t n,
                        size_t size) {
  std_nonnull(file);
  ACTIVE(*file);

  byte *ptr = std_arena_alloc(arena, n * size);
  size_t amt = std_file_readp(file, ptr, n, size);

  std_szptr read = {.raw = ptr, .size = amt * size};
  return read;
}

size_t std_file_readp(std_file *restrict file, void *restrict ptr, size_t n,
                      size_t size) {
  std_nonnull(file);
  ACTIVE(*file);

  size_t amt = fread(ptr, size, n, file->handle);

  // Failed to read line
  if (amt < n) {
    if (feof(RAW(*file))) { // EOF reached
      file->err = FERR_EOF;
    } else if (ferror(RAW(*file))) { // Error reached
      file->err = errno;
    }
  }

  return amt;
}

size_t std_file_write(std_file *restrict file, const void *restrict ptr,
                      size_t n, size_t size) {
  std_nonnull(ptr);
  std_nonnull(file);
  ACTIVE(*file);

  size_t write = fwrite(ptr, size, n, RAW(*file));
  if (write < n) {
    file->err = FERR_WRITE;
  }

  return write;
}

void std_file_flush(std_file *file) {
  std_nonnull(file);
  ACTIVE(*file);

  int res = fflush(RAW(*file));
  if (!res)
    file->err = errno;
}

uint64_t std_file_tell(std_file *file) {
  std_nonnull(file);
  ACTIVE(*file);

  long offset = ftell(RAW(*file));
  if (offset == -1)
    file->err = errno;

  return (uint64_t)offset;
}

void std_file_seek(std_file *file, long offset, std_seek_pos whence) {
  std_nonnull(file);
  ACTIVE(*file);

  int sys_whence; // System whence value based on stdio.h
  switch (whence) {
  case SEEK_SET:
    sys_whence = SEEK_SET;
    break;
  case FSEEK_CUR:
    sys_whence = SEEK_CUR;
    break;
  case FSEEK_END:
    sys_whence = SEEK_END;
    break;
  }

  int res = fseek(RAW(*file), offset, sys_whence);
  if (!res) {
    file->err = errno;
  }
}

uint64_t std_file_size(std_file *file) {
  uint64_t pos = std_file_tell(file);

  std_file_seek(file, 0, FSEEK_END);
  uint64_t size = std_file_tell(file);
  std_file_seek(file, pos, FSEEK_SET);

  return size;
}

int std_file_err(const std_file *file) {
  std_nonnull(file);
  return file->err;
}

std_string_view std_file_name(const std_file *file) {
  std_nonnull(file);
  return file->name;
}

void std_file_reset_err(std_file *file) {
  std_nonnull(file);
  file->err = 0;
}

bool std_file_is_active(const std_file *file) {
  std_nonnull(file);
  return file->active;
}

__attribute__((format(printf, 1, 2))) int
std_printf(const char *restrict format, ...) {
  va_list args;
  va_start(args, format);
  int ret = vfprintf(stdout, format, args);
  va_end(args);

  return ret;
}
