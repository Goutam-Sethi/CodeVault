#include <stdio.h>
#include <sys/stat.h>
#include <string.h>

#include "add.h"
#include "hash.h"
#include "ignore.h"

int add_file(const char *filename) {
  if (is_ignored(filename)) {
    printf("Error: '%s' is ignored by CodeVault.\n", filename);
    return 1;
  }

  struct stat file_info;

  if (stat(filename, &file_info) != 0) {
    perror("Error accessing file");
    return 1;
  }

  if (!S_ISREG(file_info.st_mode)) {
    printf("Error: '%s' is not a regular file.\n", filename);
    return 1;
  }

  unsigned long long new_hash = calculate_hash(filename);

  /* Load index into memory to check status and rewrite in a single pass. */
  FILE *index = fopen(".codevault/index", "r");

  if (index == NULL) {
    perror("Error opening index");
    return 1;
  }

  typedef struct {
    char               name[256];
    unsigned long long hash;
  } Entry;

#define MAX_INDEX_ENTRIES 1024

  Entry entries[MAX_INDEX_ENTRIES];
  int   count     = 0;
  int   found_idx = -1;

  char               temp_name[256];
  unsigned long long temp_hash;

  while (count < MAX_INDEX_ENTRIES &&
         fscanf(index, "%255s %llu", temp_name, &temp_hash) == 2) {
    entries[count].hash = temp_hash;
    strncpy(entries[count].name, temp_name, sizeof(entries[count].name) - 1);
    entries[count].name[sizeof(entries[count].name) - 1] = '\0';

    if (found_idx < 0 && strcmp(entries[count].name, filename) == 0) {
      found_idx = count;
    }

    count++;
  }

  fclose(index);

  if (found_idx >= 0 && entries[found_idx].hash == new_hash) {
    printf("'%s' is already staged.\n", filename);
    return 0;
  }

  /* Rewrite index if the file is already staged with different content. */
  if (found_idx >= 0) {
    FILE *output = fopen(".codevault/index.tmp", "w");

    if (output == NULL) {
      perror("Error updating index");
      return 1;
    }

    for (int i = 0; i < count; i++) {
      if (i == found_idx) {
        fprintf(output, "%s %llu\n", filename, new_hash);
      }
      else {
        fprintf(output, "%s %llu\n", entries[i].name, entries[i].hash);
      }
    }

    fclose(output);

    if (remove(".codevault/index") != 0) {
      perror("Error replacing index");
      return 1;
    }

    if (rename(".codevault/index.tmp", ".codevault/index") != 0) {
      perror("Error renaming index");
      return 1;
    }

    printf("Updated '%s' in staging area.\n", filename);

    return 0;
  }

  /* Skip staging if content already matches the latest commit. */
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
            unsigned long long committed_hash;

            if (sscanf(line, "%255s %llu",
                       committed_filename, &committed_hash) == 2) {
              if (strcmp(committed_filename, filename) == 0) {
                if (committed_hash == new_hash) {
                  fclose(commit_file);
                  printf("'%s' is already committed with the same content.\n",
                         filename);
                  return 0;
                }

                break;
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

  index = fopen(".codevault/index", "a");

  if (index == NULL) {
    perror("Error opening index");
    return 1;
  }

  fprintf(index, "%s %llu\n", filename, new_hash);

  fclose(index);

  printf("Added '%s' to staging area.\n", filename);

  return 0;
}
