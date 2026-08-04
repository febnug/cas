/*
 * cas_poc_l2_v2.c — Demonstrasi perbedaan:
 *   - Same core (stay di CPU 0)
 *   - HT switch (0 ↔ 2, dalam 1 physical core)
 *   - Cross physical core (0 ↔ 1, beda core, beda L1/L2)
 *   - Cross core + HT (0 ↔ 3, beda core + beda thread)
 *
 * Compile:
 *   gcc -O3 -lpthread -march=native -o cas_poc_l2_v2 cas_poc_l2_v2.c
 *
 * Run:
 *   sudo ./cas_poc_l2_v2 [iterations]
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>

#define CACHELINE_SIZE 64
#define WORKING_SET    (512L * 1024L)
#define ELEMS          (WORKING_SET / sizeof(uint64_t))

static uint64_t data[ELEMS] __attribute__((aligned(64)));

typedef struct {
    const char *label;
    int cpu_a;           /* CPU pertama */
    int cpu_b;           /* CPU kedua (kalau -1, stay di cpu_a) */
    int iterations;
    double wall_ns;
} test_case_t;

static void pin_cpu(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof(set), &set) != 0)
        perror("sched_setaffinity");
}

static double run_test(test_case_t *tc) {
    /* Warm up */
    for (int i = 0; i < ELEMS; i++) data[i] = i;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    if (tc->cpu_b < 0) {
        /* Stay mode */
        pin_cpu(tc->cpu_a);
        for (int iter = 0; iter < tc->iterations; iter++) {
            for (int i = 0; i < ELEMS; i++)
                data[i] += data[i] ^ (uint64_t)i;
        }
    } else {
        /* Migrate mode */
        for (int iter = 0; iter < tc->iterations; iter++) {
            int target = (iter & 1) ? tc->cpu_a : tc->cpu_b;
            pin_cpu(target);
            for (int i = 0; i < ELEMS; i++)
                data[i] += data[i] ^ (uint64_t)i;
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    tc->wall_ns = (t1.tv_sec - t0.tv_sec) * 1e9
                + (t1.tv_nsec - t0.tv_nsec);
    return tc->wall_ns / tc->iterations;
}

int main(int argc, char **argv) {
    int iterations = 10000;
    if (argc > 1) iterations = atoi(argv[1]);

    printf("====================================================\n");
    printf("  PoC L2 Migration Penalty — v2 (Fixed Topology)\n");
    printf("  i5-5200U | Working set: %ld KB | Iter: %d\n",
           WORKING_SET / 1024, iterations);
    printf("====================================================\n");
    printf("  Topologi:\n");
    printf("    CPU 0,2 → Core 0 fisik (HT siblings)\n");
    printf("    CPU 1,3 → Core 1 fisik (HT siblings)\n");
    printf("  Semua share L3 (3MB). L2 private per-core (256KB).\n");
    printf("====================================================\n\n");

    test_case_t tests[] = {
        {
            .label       = "STAY          (CPU 0 terus)",
            .cpu_a       = 0,
            .cpu_b       = -1,
            .iterations  = iterations,
        },
        {
            .label       = "STAY          (CPU 1 terus)",
            .cpu_a       = 1,
            .cpu_b       = -1,
            .iterations  = iterations,
        },
        {
            .label       = "HT SWITCH     (0 ↔ 2, 1 core fisik)",
            .cpu_a       = 0,
            .cpu_b       = 2,
            .iterations  = iterations,
        },
        {
            .label       = "CROSS CORE    (0 ↔ 1, beda core fisik)",
            .cpu_a       = 0,
            .cpu_b       = 1,
            .iterations  = iterations,
        },
        {
            .label       = "CROSS+HT      (0 ↔ 3, beda core+thread)",
            .cpu_a       = 0,
            .cpu_b       = 3,
            .iterations  = iterations,
        },
    };

    int n_tests = sizeof(tests) / sizeof(tests[0]);
    double results[n_tests];
    double baseline_ns = 0;

    for (int i = 0; i < n_tests; i++) {
        results[i] = run_test(&tests[i]);
        if (i == 0) baseline_ns = results[i];

        printf("  %-30s  %8.0f ns/iter",
               tests[i].label, results[i]);
        if (i > 0)
            printf("  (%6.2fx vs STAY CPU0)", results[i] / baseline_ns);
        printf("\n");
    }

    return 0;
}
