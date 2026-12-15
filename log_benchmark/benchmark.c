#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include "log.h"
#include "platform_linux.h"

#define PRODUCER_THREADS    8
#define TEST_DURATION       10
#define WARMUP_DURATION     3
#define MSG_LEN             128

#define RING_BUFFER_SIZE    65536

static volatile int g_running = 0;
static volatile int g_consumers_running = 0;

typedef struct {
    int thread_id;
    long long count;
} producer_stats_t;

typedef struct {
    int id;
    FILE *file;
    long long consumed;
    long long bytes_written;
} consumer_ctx_t;

static producer_stats_t g_producer_stats[PRODUCER_THREADS];
static consumer_ctx_t *g_consumer_ctxs = NULL;

static const char g_test_msg[MSG_LEN] =
    "This is a test log message with 128 bytes to simulate real-world logging workload.";

static const char *level_str(int level) {
    switch (level) {
        case 0: return "TRACE";
        case 1: return "DEBUG";
        case 2: return "INFO";
        case 3: return "WARN";
        case 4: return "ERROR";
        case 5: return "FATAL";
        default: return "UNKNOWN";
    }
}

static void* producer_thread(void *arg) {
    producer_stats_t *stats = (producer_stats_t*)arg;
    stats->count = 0;

    while (g_running) {
        LOG_INFO("%s [thread-%d]", g_test_msg, stats->thread_id);
        stats->count++;
    }

    return NULL;
}

static void* consumer_thread(void *arg) {
    consumer_ctx_t *ctx = (consumer_ctx_t*)arg;
    log_entry_t entry;
    char line[512];
    ctx->consumed = 0;
    ctx->bytes_written = 0;

    while (g_consumers_running) {
        if (ring_buffer_pop(g_log_ctx->buffer, &entry) != 0) {
            usleep(50);
            continue;
        }

        ctx->consumed++;

        struct tm tm_info = {0};
        time_t sec = (time_t)(entry.timestamp / 1000000);
        localtime_r(&sec, &tm_info);

        int len = snprintf(line, sizeof(line),
            "%04d-%02d-%02d %02d:%02d:%02d.%06lu [%s] [%u] %s:%d %s: %s\n",
            tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
            tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
            (unsigned long)(entry.timestamp % 1000000),
            level_str(entry.level),
            (unsigned int)entry.thread_id,
            entry.file, entry.line, entry.func,
            entry.message);

        fwrite(line, 1, len, ctx->file);
        ctx->bytes_written += len;

        if (ctx->consumed % 200 == 0) fflush(ctx->file);
    }

    fflush(ctx->file);
    return NULL;
}

static double time_diff(struct timespec *start, struct timespec *end) {
    return (end->tv_sec - start->tv_sec) + (end->tv_nsec - start->tv_nsec) / 1e9;
}

static void run_console_test(void) {
    printf("-------------------------------------------\n");
    printf("  TEST 1 — Console Only (ring buffer speed)\n");
    printf("-------------------------------------------\n\n");

    platform_linux_init();
    log_register_platform(get_linux_platform_interface());

    log_config_t config = {
        .min_level = LOG_LEVEL_INFO,
        .output_mask = LOG_OUTPUT_CONSOLE,
        .buffer_size = 4096,
        .log_filename = "benchmark.log",
        .max_file_size = 512 * 1024 * 1024,
        .max_backup_count = 1,
        .syslog_server = "127.0.0.1",
        .syslog_port = 514,
        .writer_thread_priority = 0,
        .batch_size = 100
    };

    pthread_t tid = 0;
    if (log_system_init(&config, tid) != 0) {
        fprintf(stderr, "  FAILED to init\n");
        return;
    }

    printf("  Buffer: 4096 entries  Output: Console  Threads: %d  Duration: %ds\n\n",
           PRODUCER_THREADS, TEST_DURATION);

    printf("  Warmup %ds...", WARMUP_DURATION); fflush(stdout);
    g_running = 1;

    pthread_t workers[PRODUCER_THREADS];
    for (int i = 0; i < PRODUCER_THREADS; i++) {
        g_producer_stats[i].thread_id = i;
        g_producer_stats[i].count = 0;
        pthread_create(&workers[i], NULL, producer_thread, &g_producer_stats[i]);
    }

    sleep(WARMUP_DURATION);
    printf(" done.\n");

    for (int i = 0; i < PRODUCER_THREADS; i++) g_producer_stats[i].count = 0;
    atomic_store(&g_log_ctx->dropped_logs, 0);

    printf("  Running   %ds...", TEST_DURATION); fflush(stdout);

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    sleep(TEST_DURATION);
    clock_gettime(CLOCK_MONOTONIC, &end);
    g_running = 0;

    for (int i = 0; i < PRODUCER_THREADS; i++) pthread_join(workers[i], NULL);
    printf(" done.\n\n");

    double elapsed = time_diff(&start, &end);

    long long total_produced = 0;
    for (int i = 0; i < PRODUCER_THREADS; i++) total_produced += g_producer_stats[i].count;

    uint32_t dropped = atomic_load(&g_log_ctx->dropped_logs);

    log_system_cleanup();

    printf("  ┌────────────────────────────────┐\n");
    printf("  │  Producers           %8lld   │\n", total_produced);
    printf("  │  Dropped             %8u   │\n", dropped);
    printf("  │  Duration              %5.1fs  │\n", elapsed);
    printf("  │  Rate              %8.0f /s │\n", total_produced / elapsed);
    printf("  └────────────────────────────────┘\n\n");
}

static void run_file_test(int num_consumers) {
    printf("-------------------------------------------\n");
    printf("  TEST 2 — File Write (%d consumer%s)\n", num_consumers, num_consumers > 1 ? "s" : "");
    printf("-------------------------------------------\n\n");

    platform_linux_init();
    log_register_platform(get_linux_platform_interface());

    log_config_t config = {
        .min_level = LOG_LEVEL_TRACE,
        .output_mask = 0,
        .buffer_size = RING_BUFFER_SIZE,
        .log_filename = "benchmark.log",
        .max_file_size = 512 * 1024 * 1024,
        .max_backup_count = 1,
        .syslog_server = "127.0.0.1",
        .syslog_port = 514,
        .writer_thread_priority = 0,
        .batch_size = 100
    };

    pthread_t tid = 0;
    if (log_system_init(&config, tid) != 0) {
        fprintf(stderr, "  FAILED to init\n");
        return;
    }

    g_consumer_ctxs = calloc(num_consumers, sizeof(consumer_ctx_t));
    pthread_t *consumer_threads = malloc(num_consumers * sizeof(pthread_t));

    char fname[64];
    for (int i = 0; i < num_consumers; i++) {
        g_consumer_ctxs[i].id = i;
        snprintf(fname, sizeof(fname), "benchmark.%d.log", i);
        unlink(fname);
        g_consumer_ctxs[i].file = fopen(fname, "w");
        g_consumer_ctxs[i].consumed = 0;
    }

    printf("  Buffer: %d entries  Output: File  Consumers: %d  Producers: %d\n\n",
           RING_BUFFER_SIZE, num_consumers, PRODUCER_THREADS);

    printf("  [Phase 1] Filling ring buffer...\n");

    g_consumers_running = 1;
    for (int i = 0; i < num_consumers; i++) {
        pthread_create(&consumer_threads[i], NULL, consumer_thread, &g_consumer_ctxs[i]);
    }

    g_running = 1;
    pthread_t workers[PRODUCER_THREADS];
    for (int i = 0; i < PRODUCER_THREADS; i++) {
        g_producer_stats[i].thread_id = i;
        pthread_create(&workers[i], NULL, producer_thread, &g_producer_stats[i]);
    }

    while (1) {
        uint32_t cnt = g_log_ctx->platform->atomic.load(&g_log_ctx->buffer->count);
        if (cnt >= (uint32_t)g_log_ctx->buffer->capacity - 10) break;
        usleep(1000);
    }
    g_running = 0;
    for (int i = 0; i < PRODUCER_THREADS; i++) pthread_join(workers[i], NULL);

    uint32_t fill_count = g_log_ctx->platform->atomic.load(&g_log_ctx->buffer->count);
    printf("  [Phase 1] Buffer full: %u entries. Producers stopped.\n", fill_count);
    printf("  [Phase 2] Draining buffer...\n");

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    int timeout = 120;
    while (timeout > 0) {
        uint32_t cnt = g_log_ctx->platform->atomic.load(&g_log_ctx->buffer->count);
        if (cnt == 0) break;
        usleep(100000);
        timeout--;
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    g_consumers_running = 0;
    for (int i = 0; i < num_consumers; i++) pthread_join(consumer_threads[i], NULL);

    double elapsed = time_diff(&start, &end);

    long long total_consumed = 0;
    long long total_bytes = 0;
    for (int i = 0; i < num_consumers; i++) {
        total_consumed += g_consumer_ctxs[i].consumed;
        total_bytes += g_consumer_ctxs[i].bytes_written;
        fclose(g_consumer_ctxs[i].file);
    }

    log_system_cleanup();

    printf("  done. (%.1fs)\n\n", elapsed);

    printf("  ┌──────────────────────────────────────┐\n");
    printf("  │  Buffer filled          %8u   │\n", fill_count);
    printf("  │  Total consumed         %8lld   │\n", total_consumed);
    printf("  │  Drain time                %5.1fs  │\n", elapsed);
    printf("  │  Drain rate          %10.0f /s │\n", total_consumed / (elapsed > 0 ? elapsed : 1.0));
    printf("  │  Total bytes written  %8.1f MB   │\n", total_bytes / (1024.0 * 1024.0));
    printf("  ├──────────────────────────────────────┤\n");
    printf("  │  Per-consumer breakdown:            │\n");
    for (int i = 0; i < num_consumers; i++) {
        printf("  │    Consumer %d: %6lld logs  %5.1f MB  │\n",
               i, g_consumer_ctxs[i].consumed,
               g_consumer_ctxs[i].bytes_written / (1024.0 * 1024.0));
    }
    printf("  └──────────────────────────────────────┘\n\n");

    free(g_consumer_ctxs);
    free(consumer_threads);
    g_consumer_ctxs = NULL;
}

int main(void) {
    printf("==============================================\n");
    printf("   High-Performance Log System Benchmark\n");
    printf("==============================================\n\n");

    run_console_test();

    int consumer_counts[] = {1, 2, 4, 8};
    for (size_t i = 0; i < sizeof(consumer_counts) / sizeof(consumer_counts[0]); i++) {
        run_file_test(consumer_counts[i]);
    }

    printf("==============================================\n");
    printf("   All tests complete.\n");
    printf("==============================================\n");

    return 0;
}
