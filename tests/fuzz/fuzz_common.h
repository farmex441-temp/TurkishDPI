/*
 * Shared bits of the fuzz harnesses (tests/fuzz/README.md).
 *
 * A harness is one LLVMFuzzerTestOneInput(data, size) that feeds the bytes to
 * a function that handles hostile input and asserts that function's documented
 * invariants. FUZZ_CHECK aborts: libFuzzer and the replay driver both report
 * an abort as a crash and keep the input as the reproducer.
 */
#ifndef TURKISHDPI_FUZZ_COMMON_H
#define TURKISHDPI_FUZZ_COMMON_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define FUZZ_CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "FUZZ_CHECK failed: %s (%s:%d)\n", #c, __FILE__, __LINE__); \
    fflush(stderr); abort(); } } while (0)

#endif
