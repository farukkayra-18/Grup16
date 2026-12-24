/**
 * @file utils.c
 * @brief Zaman ölçümü, iş parçacığı güvenli loglama ve yardımcı işlevlerin gerçeklenmesi.
 */

#include "utils.h"
#include "os_compat.h"

#include <stdarg.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
    #include <windows.h>
    static LARGE_INTEGER g_perf_freq;
    static LARGE_INTEGER g_start_counter;
#else
    #include <time.h>
    #include <sys/resource.h>
    static struct timespec g_start_ts;
#endif

static os_mutex_t g_log_mutex;
static FILE *g_log_file = NULL;
static bool g_verbose_console = true;
static bool g_logger_initialized = false;

int logger_init(const char *log_file_path, bool verbose_console) {
    os_mutex_init(&g_log_mutex);
    g_verbose_console = verbose_console;

#ifdef _WIN32
    QueryPerformanceFrequency(&g_perf_freq);
    QueryPerformanceCounter(&g_start_counter);
#else
    clock_gettime(CLOCK_MONOTONIC, &g_start_ts);
#endif

    if (log_file_path != NULL && log_file_path[0] != '\0') {
        g_log_file = fopen(log_file_path, "w");
        if (!g_log_file) {
            fprintf(stderr, "[HATA] Log dosyasi acilamadi: %s\n", log_file_path);
            os_mutex_destroy(&g_log_mutex);
            return -1;
        }
        /* Performans için dosya tamponlamasını etkinleştir */
        setvbuf(g_log_file, NULL, _IOFBF, 65536);
    }

    g_logger_initialized = true;
    return 0;
}

void logger_close(void) {
    if (!g_logger_initialized) return;

    os_mutex_lock(&g_log_mutex);
    if (g_log_file != NULL) {
        fflush(g_log_file);
        fclose(g_log_file);
        g_log_file = NULL;
    }
    os_mutex_unlock(&g_log_mutex);

    os_mutex_destroy(&g_log_mutex);
    g_logger_initialized = false;
}

double get_time_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - g_start_counter.QuadPart) * 1000.0 / (double)g_perf_freq.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double sec = (double)(now.tv_sec - g_start_ts.tv_sec);
    double nsec = (double)(now.tv_nsec - g_start_ts.tv_nsec);
    return sec * 1000.0 + nsec / 1000000.0;
#endif
}

double get_process_cpu_time_ms(void) {
#ifdef _WIN32
    FILETIME create_t, exit_t, kernel_t, user_t;
    if (GetProcessTimes(GetCurrentProcess(), &create_t, &exit_t, &kernel_t, &user_t)) {
        ULARGE_INTEGER k, u;
        k.LowPart = kernel_t.dwLowDateTime;
        k.HighPart = kernel_t.dwHighDateTime;
        u.LowPart = user_t.dwLowDateTime;
        u.HighPart = user_t.dwHighDateTime;
        /* FILETIME 100 nanosaniye cinsindendir -> ms için 10000'e böl */
        return (double)(k.QuadPart + u.QuadPart) / 10000.0;
    }
    return 0.0;
#else
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        double user_ms = usage.ru_utime.tv_sec * 1000.0 + usage.ru_utime.tv_usec / 1000.0;
        double sys_ms = usage.ru_stime.tv_sec * 1000.0 + usage.ru_stime.tv_usec / 1000.0;
        return user_ms + sys_ms;
    }
    return 0.0;
#endif
}

void log_message(LogLevel level, const char *tag, const char *fmt, ...) {
    if (!g_logger_initialized) return;

    double elapsed_ms = get_time_ms();
    char msg_buf[512];

    va_list args;
    va_start(args, fmt);
    vsnprintf(msg_buf, sizeof(msg_buf), fmt, args);
    va_end(args);

    os_mutex_lock(&g_log_mutex);

    /* Dosya logu açıksa tüm olayları eksiksiz yaz */
    if (g_log_file != NULL) {
        fprintf(g_log_file, "[%9.2f ms] [%-8s] %s\n", elapsed_ms, tag, msg_buf);
    }

    /* Konsola yazdırılacak seviye kontrolü */
    if (g_verbose_console || level <= LOG_LEVEL_INFO) {
        fprintf(stdout, "[%9.2f ms] [%-8s] %s\n", elapsed_ms, tag, msg_buf);
        if (level <= LOG_LEVEL_DEADLOCK) {
            fflush(stdout);
        }
    }

    os_mutex_unlock(&g_log_mutex);
}

char *trim_whitespace(char *str) {
    if (!str) return str;
    while (*str && isspace((unsigned char)*str)) {
        str++;
    }
    if (*str == '\0') return str;

    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) {
        *end = '\0';
        end--;
    }
    return str;
}
