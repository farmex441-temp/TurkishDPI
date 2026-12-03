/*
 * Replay driver: runs LLVMFuzzerTestOneInput over files, so every harness also
 * builds with a plain compiler (gcc, clang, MSVC) without libFuzzer - for the
 * seed corpus in a normal unit-test build, or to reproduce a crash file.
 *
 *   replay <file-or-folder>...
 *
 * A folder is read one level deep. Exit code 0: every input ran (an assertion
 * in the harness aborts the process instead).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include "fuzz_common.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

static long ran;
static const char *current;

/* a failed FUZZ_CHECK aborts: say which file it was (the reproducer) */
static void on_abort(int sig) {
    (void)sig;
    fprintf(stderr, "replay: failing input: %s\n", current ? current : "?");
    fflush(stderr);
}

static void run_file(const char *path) {
    FILE *f = fopen(path, "rb");
    current = path;
    unsigned char *buf = NULL, *exact;
    size_t cap = 0, n = 0, got;
    if (!f) { fprintf(stderr, "replay: cannot open %s\n", path); exit(2); }
    for (;;) {
        if (n == cap) {
            cap = cap ? cap * 2 : 4096;
            buf = (unsigned char *)realloc(buf, cap);
            if (!buf) { fprintf(stderr, "replay: out of memory\n"); exit(2); }
        }
        got = fread(buf + n, 1, cap - n, f);
        if (got == 0) break;
        n += got;
    }
    fclose(f);
    /* the harness gets a buffer of exactly n bytes, so ASan sees an over-read */
    exact = (unsigned char *)malloc(n ? n : 1);
    if (!exact) { fprintf(stderr, "replay: out of memory\n"); exit(2); }
    if (n) memcpy(exact, buf, n);
    LLVMFuzzerTestOneInput(exact, n);
    free(exact);
    free(buf);
    ran++;
}

static void run_path(const char *path) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
        char pat[1024];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(pat, sizeof pat, "%s\\*", path);
        h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            char full[1024];
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            snprintf(full, sizeof full, "%s\\%s", path, fd.cFileName);
            run_file(full);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        return;
    }
#else
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        if (!d) return;
        while ((e = readdir(d)) != NULL) {
            char full[1024];
            if (e->d_name[0] == '.') continue;
            snprintf(full, sizeof full, "%s/%s", path, e->d_name);
            if (stat(full, &st) == 0 && S_ISREG(st.st_mode)) run_file(full);
        }
        closedir(d);
        return;
    }
#endif
    run_file(path);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: replay <file-or-folder>...\n"); return 2; }
    signal(SIGABRT, on_abort);
    for (int i = 1; i < argc; i++) run_path(argv[i]);
    printf("replay: %ld input(s) ran\n", ran);
    return 0;
}
