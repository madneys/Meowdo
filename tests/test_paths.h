#ifndef MEOWDO_TEST_PATHS_H
#define MEOWDO_TEST_PATHS_H

#include "storage.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void init_test_paths(AppPaths *paths) {
    char dir[] = "/tmp/meowdo-test-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        exit(EXIT_FAILURE);
    }
    storage_init_paths(paths, dir);
    assert(strcmp(paths->base_dir, dir) == 0);
}

static void remove_test_files(const AppPaths *paths) {
    const char *files[] = {
        paths->todos_file, paths->dated_file, paths->monthly_file,
        paths->rules_file, paths->tags_file, paths->state_file
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        if (remove(files[i]) != 0 && errno != ENOENT) {
            perror("remove");
            exit(EXIT_FAILURE);
        }
    }
    if (rmdir(paths->base_dir) != 0) {
        perror("rmdir");
        exit(EXIT_FAILURE);
    }
}

#endif
