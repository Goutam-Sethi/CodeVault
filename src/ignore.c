#include <stdio.h>
#include <string.h>
#include <fnmatch.h>

#include "ignore.h"

/*
 * In-memory cache for .codevaultignore patterns.
 * cached_is_dir marks directory patterns (originally ending with '/').
 */

#define MAX_PATTERNS 256
#define MAX_PATTERN_LEN 256

static char  cached_patterns[MAX_PATTERNS][MAX_PATTERN_LEN];
static int   cached_is_dir[MAX_PATTERNS];
static int   cached_count  = 0;
static int   cache_loaded  = 0;

static void load_patterns(void) {
  cache_loaded = 1; /* Mark loaded to prevent repeated disk checks if file is absent */
  cached_count = 0;

  FILE *file = fopen(".codevaultignore", "r");

  if (file == NULL) {
    return;
  }

  char line[MAX_PATTERN_LEN];

  while (cached_count < MAX_PATTERNS &&
         fgets(line, sizeof(line), file) != NULL) {
    line[strcspn(line, "\n")] = '\0';

    if (line[0] == '\0' || line[0] == '#') {
      continue;
    }

    int length = strlen(line);
    int is_dir = 0;

    if (length > 0 && line[length - 1] == '/') {
      line[length - 1] = '\0';
      is_dir = 1;
    }

    strncpy(cached_patterns[cached_count], line, MAX_PATTERN_LEN - 1);
    cached_patterns[cached_count][MAX_PATTERN_LEN - 1] = '\0';
    cached_is_dir[cached_count] = is_dir;
    cached_count++;
  }

  fclose(file);
}

int is_ignored(const char *path) {
  /* Fast path: .codevault is always ignored. */
  if (strncmp(path, ".codevault", 10) == 0) {
    return 1;
  }

  /* Lazy-load patterns on first invocation. */
  if (!cache_loaded) {
    load_patterns();
  }

  for (int i = 0; i < cached_count; i++) {
    if (cached_is_dir[i]) {
      if (strstr(path, cached_patterns[i]) != NULL) {
        return 1;
      }
    }
    else {
      if (fnmatch(cached_patterns[i], path, 0) == 0) {
        return 1;
      }
    }
  }

  return 0;
}
