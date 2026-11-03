/* _POSIX_C_SOURCE exposes strdup() under -std=c11 (POSIX.1-2008). */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <dirent.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "status.h"
#include "hash.h"
#include "ignore.h"

/* Hash table mapping file paths to content hashes with separate chaining. */
#define HT_BUCKETS 128

typedef struct HNode {
  char               *key;    /* Heap-allocated file path */
  unsigned long long  value;
  struct HNode       *next;
} HNode;

typedef struct {
  HNode *buckets[HT_BUCKETS];
} HTable;

/* DJB2 hash for string path lookup. */
static unsigned int ht_bucket(const char *key) {
  unsigned long h = 5381;

  while (*key) {
    h = ((h << 5) + h) ^ (unsigned char)*key;
    key++;
  }

  return (unsigned int)(h % HT_BUCKETS);
}

static void ht_init(HTable *t) {
  for (int i = 0; i < HT_BUCKETS; i++) {
    t->buckets[i] = NULL;
  }
}

/* Inserts or updates an entry. Returns 0 on success, -1 on allocation failure. */
static int ht_insert(HTable *t, const char *key, unsigned long long value) {
  unsigned int idx = ht_bucket(key);
  HNode *node = t->buckets[idx];

  while (node != NULL) {
    if (strcmp(node->key, key) == 0) {
      node->value = value;
      return 0;
    }

    node = node->next;
  }

  HNode *new_node = malloc(sizeof(HNode));

  if (new_node == NULL) {
    perror("malloc");
    return -1;
  }

  new_node->key = strdup(key);

  if (new_node->key == NULL) {
    perror("strdup");
    free(new_node);
    return -1;
  }

  new_node->value = value;
  new_node->next  = t->buckets[idx];
  t->buckets[idx] = new_node;

  return 0;
}

/* Returns 1 and sets *value_out if found (value_out optional), or 0 if absent. */
static int ht_lookup(const HTable *t, const char *key,
                     unsigned long long *value_out) {
  unsigned int idx  = ht_bucket(key);
  const HNode *node = t->buckets[idx];

  while (node != NULL) {
    if (strcmp(node->key, key) == 0) {
      if (value_out != NULL) {
        *value_out = node->value;
      }

      return 1;
    }

    node = node->next;
  }

  return 0;
}

/* Releases all nodes and heap-allocated keys. */
static void ht_free(HTable *t) {
  for (int i = 0; i < HT_BUCKETS; i++) {
    HNode *node = t->buckets[i];

    while (node != NULL) {
      HNode *next = node->next;
      free(node->key);
      free(node);
      node = next;
    }

    t->buckets[i] = NULL;
  }
}

/* Recursively scans working directory and prints file status against index and HEAD. */
static void scan_directory(const char *directory,
                            const HTable *tracked_ht,
                            const HTable *committed_ht,
                            int depth) {
  DIR *dir = opendir(directory);

  if (dir == NULL) {
    perror("Error opening directory");
    return;
  }

  struct dirent *entry;

  if (strcmp(directory, ".") != 0) {
    printf("\n");

    for (int i = 0; i < depth; i++) {
      printf("  ");
    }

    const char *directory_name = strrchr(directory, '/');

    if (directory_name != NULL) {
      printf("%s/\n", directory_name + 1);
    }
    else {
      printf("%s/\n", directory);
    }
  }

  while ((entry = readdir(dir)) != NULL) {
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
      continue;
    }

    char path[1024];

    if (strcmp(directory, ".") == 0) {
      snprintf(path, sizeof(path), "%s", entry->d_name);
    }
    else {
      snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
    }

    if (is_ignored(path)) {
      continue;
    }

    struct stat file_info;

    if (stat(path, &file_info) != 0) {
      continue;
    }

    if (S_ISDIR(file_info.st_mode)) {
      scan_directory(path, tracked_ht, committed_ht, depth + 1);
      continue;
    }

    if (!S_ISREG(file_info.st_mode)) {
      continue;
    }

    int staged    = ht_lookup(tracked_ht,   path, NULL);
    unsigned long long committed_hash = 0;
    int committed = ht_lookup(committed_ht, path, &committed_hash);

    unsigned long long current_hash = calculate_hash(path);

    for (int j = 0; j < depth + 1; j++) {
      printf("  ");
    }

    if (staged) {
      printf("%-25s [staged]\n", entry->d_name);
    }
    else if (committed) {
      if (current_hash == committed_hash) {
        printf("%-25s [committed]\n", entry->d_name);
      }
      else {
        printf("%-25s [modified]\n", entry->d_name);
      }
    }
    else {
      printf("%-25s [untracked]\n", entry->d_name);
    }
  }

  closedir(dir);
}

int status_repository(void) {
  /* Load staging index into hash table. */
  FILE *index = fopen(".codevault/index", "r");

  if (index == NULL) {
    perror("Error opening index");
    return 1;
  }

  HTable tracked_ht;
  ht_init(&tracked_ht);

  char   index_filename[256];
  unsigned long long index_hash;

  while (fscanf(index, "%255s %llu", index_filename, &index_hash) == 2) {
    if (ht_insert(&tracked_ht, index_filename, index_hash) != 0) {
      fclose(index);
      ht_free(&tracked_ht);
      return 1;
    }
  }

  fclose(index);

  /* Load latest commit entries into hash table. */
  HTable committed_ht;
  ht_init(&committed_ht);

  FILE *branch = fopen(".codevault/refs/heads/main", "r");

  if (branch != NULL) {
    unsigned long long commit_hash;

    if (fscanf(branch, "%llu", &commit_hash) == 1) {
      fclose(branch);

      char commit_path[256];

      snprintf(commit_path, sizeof(commit_path),
               ".codevault/objects/%llu", commit_hash);

      FILE *commit_file = fopen(commit_path, "r");

      if (commit_file != NULL) {
        char line[512];
        int  reading_files = 0;

        while (fgets(line, sizeof(line), commit_file) != NULL) {
          if (strncmp(line, "files:", 6) == 0) {
            reading_files = 1;
            continue;
          }

          if (reading_files) {
            char               committed_filename[256];
            unsigned long long file_hash;

            if (sscanf(line, "%255s %llu",
                       committed_filename, &file_hash) == 2) {
              if (ht_insert(&committed_ht, committed_filename, file_hash) != 0) {
                fclose(commit_file);
                ht_free(&tracked_ht);
                ht_free(&committed_ht);
                return 1;
              }
            }
          }
        }

        fclose(commit_file);
      }
    }
    else {
      fclose(branch);
    }
  }

  printf("CodeVault status\n");
  printf("================\n\n");

  scan_directory(".", &tracked_ht, &committed_ht, 0);

  ht_free(&tracked_ht);
  ht_free(&committed_ht);

  return 0;
}
