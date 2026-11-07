#include <stdio.h>

#include "hash.h"

/* 64-bit FNV-1a hash of file contents using 4096-byte chunk buffered reads. */
unsigned long long calculate_hash(const char *filename) {
  FILE *file = fopen(filename, "rb");

  if (file == NULL) {
    perror("Error opening file");
    return 0;
  }

  unsigned long long hash = 14695981039346656037ULL;

  unsigned char buffer[4096];
  size_t bytes_read;

  while ((bytes_read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
    for (size_t i = 0; i < bytes_read; i++) {
      hash ^= buffer[i];
      hash *= 1099511628211ULL;
    }
  }

  fclose(file);

  return hash;
}
