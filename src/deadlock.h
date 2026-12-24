/**
 * @file deadlock.h
 * @brief Kilitlenme (Deadlock) Tespit Modülü — Bekleme Grafiği (Wait-for Graph),
 *        Kaynak Tahsis Grafiği (Resource Allocation Graph), döngüsel bekleme,
 *        bloke olmuş iş parçacıkları ve kaynak çekişmesi analizi.
 */

#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "common/os_compat.h"
#include "config.h"
#include "metrics.h"

#include <stdbool.h>

/* İş parçacığı bekleme durumları */
typedef enum {
    THREAD_STATE_RUNNING = 0,
    THREAD_STATE_WAIT_MUTEX = 1,       /* Bir tampon mutex kilidi için bekliyor */
    THREAD_STATE_WAIT_BUF_FULL = 2,    /* Dolu tamponda boş yer açılmasını bekliyor */
    THREAD_STATE_WAIT_BUF_EMPTY = 3    /* Boş tampona veri gelmesini bekliyor */
} ThreadWaitState;

/* İzlenen iş parçacığı bilgisi */
typedef struct {
    char id[MAX_NAME_LEN];
    ThreadWaitState state;
    int waiting_resource;              /* Beklenen tampon/kilit indeksi (-1: yok) */
    int held_resources[MAX_BUFFERS];   /* Tutulan kilitler (1 = tutuyor, 0 = tutmuyor) */
    double block_start_ms;             /* Bloke olmaya başlama zamanı */
    bool abort_flag;                   /* Kilitlenme kurtarma için kurban işareti */
} TrackedThread;

/* Kilitlenme tespit sistemi */
typedef struct {
    os_mutex_t lock;
    TrackedThread threads[MAX_THREADS];
    int thread_count;

    char resource_names[MAX_BUFFERS][MAX_NAME_LEN];
    int resource_owner[MAX_BUFFERS];   /* Her kaynağın anlık mutex sahibi (-1: boş) */
    int resource_count;

    SystemMetrics *metrics;
    os_atomic_int_t *running_flag;
    os_thread_t monitor_thread;
    bool monitor_started;

    /* İstatistikler */
    long circular_wait_detections;
    long buffer_stall_detections;
    long high_contention_events;
} DeadlockDetector;

/* Kilitlenme tespit modülünü başlatır */
void deadlock_init(DeadlockDetector *dd, const SystemConfig *cfg,
                   SystemMetrics *metrics, os_atomic_int_t *running_flag);

/* Kaynakları serbest bırakır */
void deadlock_destroy(DeadlockDetector *dd);

/* İzlenecek iş parçacığını kaydeder (metrics thread_idx ile eşleşir) */
void deadlock_register_thread(DeadlockDetector *dd, int thread_idx, const char *id);

/* Arka plan izleme iş parçacığını başlatır ve durdurur */
int deadlock_start_monitor(DeadlockDetector *dd);
void deadlock_stop_monitor(DeadlockDetector *dd);

/* Mutex ve tampon durum bildirimleri */
void deadlock_notify_wait_mutex(DeadlockDetector *dd, int thread_idx, int res_idx);
void deadlock_notify_acquire_mutex(DeadlockDetector *dd, int thread_idx, int res_idx);
void deadlock_notify_release_mutex(DeadlockDetector *dd, int thread_idx, int res_idx);
void deadlock_notify_cancel_wait(DeadlockDetector *dd, int thread_idx);
void deadlock_notify_wait_buffer(DeadlockDetector *dd, int thread_idx, int res_idx, bool waiting_for_space);
void deadlock_notify_running(DeadlockDetector *dd, int thread_idx);

/* Kilitlenme tespit edildiğinde kurban iş parçacığının beklemeden çıkması gerekip gerekmediğini kontrol eder */
bool deadlock_check_and_clear_abort(DeadlockDetector *dd, int thread_idx);

#endif /* DEADLOCK_H */
