/**
 * @file deadlock.c
 * @brief Kilitlenme (Deadlock) Tespit Modülü gerçeklenmesi.
 *
 * İzleme iş parçacığı her 100 ms'de bir:
 *  1) Bekleme Grafiği (Wait-for Graph) üzerinde DFS ile döngüsel bekleme (circular wait) arar.
 *  2) Tampon doluluk/boşluk kaynaklı döngüsel tıkanmaları kontrol eder.
 *  3) Uzun süre bloke kalan iş parçacıklarını ve kaynak çekişmesini (resource contention) raporlar.
 *  4) Gerçek bir kilitlenme döngüsü yakalandığında olayı loglar, metrik sayacını artırır
 *     ve deneyin ölçümlere devam edebilmesi için döngüdeki bir kurban iş parçacığına kurtarma sinyali verir.
 */

#include "deadlock.h"
#include "common/utils.h"

#include <stdio.h>
#include <string.h>

#define MONITOR_INTERVAL_MS   100
#define BLOCK_WARN_THRESH_MS  1500.0
#define CONTENTION_THRESHOLD  3

void deadlock_init(DeadlockDetector *dd, const SystemConfig *cfg,
                   SystemMetrics *metrics, os_atomic_int_t *running_flag) {
    memset(dd, 0, sizeof(DeadlockDetector));
    os_mutex_init(&dd->lock);
    dd->metrics = metrics;
    dd->running_flag = running_flag;
    dd->resource_count = cfg->buffer_count;

    for (int i = 0; i < cfg->buffer_count; i++) {
        strncpy(dd->resource_names[i], cfg->buffers[i].name, MAX_NAME_LEN - 1);
        dd->resource_owner[i] = -1;
    }

    for (int i = 0; i < MAX_THREADS; i++) {
        dd->threads[i].waiting_resource = -1;
        dd->threads[i].state = THREAD_STATE_RUNNING;
    }
}

void deadlock_destroy(DeadlockDetector *dd) {
    os_mutex_destroy(&dd->lock);
}

void deadlock_register_thread(DeadlockDetector *dd, int thread_idx, const char *id) {
    if (thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    strncpy(dd->threads[thread_idx].id, id, MAX_NAME_LEN - 1);
    dd->threads[thread_idx].state = THREAD_STATE_RUNNING;
    dd->threads[thread_idx].waiting_resource = -1;
    dd->threads[thread_idx].abort_flag = false;
    if (thread_idx + 1 > dd->thread_count) {
        dd->thread_count = thread_idx + 1;
    }
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_wait_mutex(DeadlockDetector *dd, int thread_idx, int res_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    dd->threads[thread_idx].state = THREAD_STATE_WAIT_MUTEX;
    dd->threads[thread_idx].waiting_resource = res_idx;
    dd->threads[thread_idx].block_start_ms = get_time_ms();
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_acquire_mutex(DeadlockDetector *dd, int thread_idx, int res_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    dd->threads[thread_idx].state = THREAD_STATE_RUNNING;
    dd->threads[thread_idx].waiting_resource = -1;
    if (res_idx >= 0 && res_idx < dd->resource_count) {
        dd->threads[thread_idx].held_resources[res_idx] = 1;
        dd->resource_owner[res_idx] = thread_idx;
    }
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_release_mutex(DeadlockDetector *dd, int thread_idx, int res_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    if (res_idx >= 0 && res_idx < dd->resource_count) {
        dd->threads[thread_idx].held_resources[res_idx] = 0;
        if (dd->resource_owner[res_idx] == thread_idx) {
            dd->resource_owner[res_idx] = -1;
        }
    }
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_cancel_wait(DeadlockDetector *dd, int thread_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    dd->threads[thread_idx].state = THREAD_STATE_RUNNING;
    dd->threads[thread_idx].waiting_resource = -1;
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_wait_buffer(DeadlockDetector *dd, int thread_idx, int res_idx, bool waiting_for_space) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    dd->threads[thread_idx].state = waiting_for_space ? THREAD_STATE_WAIT_BUF_FULL : THREAD_STATE_WAIT_BUF_EMPTY;
    dd->threads[thread_idx].waiting_resource = res_idx;
    dd->threads[thread_idx].block_start_ms = get_time_ms();
    os_mutex_unlock(&dd->lock);
}

void deadlock_notify_running(DeadlockDetector *dd, int thread_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return;
    os_mutex_lock(&dd->lock);
    dd->threads[thread_idx].state = THREAD_STATE_RUNNING;
    dd->threads[thread_idx].waiting_resource = -1;
    os_mutex_unlock(&dd->lock);
}

bool deadlock_check_and_clear_abort(DeadlockDetector *dd, int thread_idx) {
    if (!dd || thread_idx < 0 || thread_idx >= MAX_THREADS) return false;
    os_mutex_lock(&dd->lock);
    bool val = dd->threads[thread_idx].abort_flag;
    dd->threads[thread_idx].abort_flag = false;
    os_mutex_unlock(&dd->lock);
    return val;
}

/**
 * @brief Bekleme Grafiği (Wait-for Graph) üzerinde DFS ile döngü arar.
 *
 * Her düğüm bir iş parçacığıdır. Eğer Ti, R kaynağının mutex'ini bekliyorsa
 * ve R'nin anlık sahibi Tj ise, grafiğe Ti -> Tj kenarı eklenir.
 */
static void check_wait_for_graph(DeadlockDetector *dd) {
    int n = dd->thread_count;
    int next_node[MAX_THREADS];
    int color[MAX_THREADS]; /* 0: beyaz (ziyaret edilmedi), 1: gri (yığında), 2: siyah (tamamlandı) */

    for (int i = 0; i < n; i++) {
        next_node[i] = -1;
        color[i] = 0;
        if (dd->threads[i].state == THREAD_STATE_WAIT_MUTEX) {
            int res = dd->threads[i].waiting_resource;
            if (res >= 0 && res < dd->resource_count) {
                int owner = dd->resource_owner[res];
                if (owner >= 0 && owner != i) {
                    next_node[i] = owner;
                }
            }
        }
    }

    for (int start = 0; start < n; start++) {
        if (color[start] != 0 || next_node[start] == -1) continue;

        int curr = start;
        while (curr != -1 && color[curr] == 0) {
            color[curr] = 1;
            int nxt = next_node[curr];
            if (nxt != -1 && color[nxt] == 1) {
                /* DÖNGÜSEL BEKLEME (CIRCULAR WAIT) TESPİT EDİLDİ! */
                char cycle_desc[384];
                int pos = 0;
                int v = nxt;
                int victim = nxt;
                int guard = 0;

                pos += snprintf(cycle_desc + pos, sizeof(cycle_desc) - (size_t)pos,
                                "Dongusel Bekleme (WFG): ");
                do {
                    int wres = dd->threads[v].waiting_resource;
                    const char *rname = (wres >= 0 && wres < dd->resource_count)
                                        ? dd->resource_names[wres] : "?";
                    pos += snprintf(cycle_desc + pos, sizeof(cycle_desc) - (size_t)pos,
                                    "%s --(%s_mutex)--> ", dd->threads[v].id, rname);
                    if (v > victim) victim = v;
                    v = next_node[v];
                    guard++;
                } while (v != nxt && v != -1 && guard <= n);

                pos += snprintf(cycle_desc + pos, sizeof(cycle_desc) - (size_t)pos,
                                "%s", dd->threads[nxt].id);

                dd->circular_wait_detections++;
                if (dd->metrics) {
                    metrics_record_deadlock(dd->metrics);
                }

                /* Kurban iş parçacığını kurtarma için işaretle */
                dd->threads[victim].abort_flag = true;

                log_message(LOG_LEVEL_DEADLOCK, "DEADLOCK",
                            "KILITLENME TESPIT EDILDI! %s | Kurtarma kurbani: %s",
                            cycle_desc, dd->threads[victim].id);
                break;
            }
            curr = nxt;
        }

        /* Ziyaret edilen gri düğümleri siyah olarak işaretle */
        curr = start;
        while (curr != -1 && color[curr] == 1) {
            color[curr] = 2;
            curr = next_node[curr];
        }
    }
}

/**
 * @brief Kaynak çekişmesini (resource contention) ve uzun süreli blokeleri analiz eder.
 */
static void check_contention_and_blocks(DeadlockDetector *dd, double now_ms, int tick_count) {
    int waiters_per_res[MAX_BUFFERS];
    memset(waiters_per_res, 0, sizeof(waiters_per_res));

    int blocked_count = 0;
    for (int i = 0; i < dd->thread_count; i++) {
        if (dd->threads[i].state != THREAD_STATE_RUNNING) {
            int res = dd->threads[i].waiting_resource;
            if (res >= 0 && res < dd->resource_count) {
                waiters_per_res[res]++;
            }
            double blocked_ms = now_ms - dd->threads[i].block_start_ms;
            if (blocked_ms >= BLOCK_WARN_THRESH_MS) {
                blocked_count++;
            }
        }
    }

    /* Yüksek kaynak çekişmesi kontrolü (log kirliliğini önlemek için her 2 sn'de bir raporla) */
    if (tick_count % 20 == 0) {
        for (int r = 0; r < dd->resource_count; r++) {
            if (waiters_per_res[r] >= CONTENTION_THRESHOLD) {
                dd->high_contention_events++;
                log_message(LOG_LEVEL_SYNC, "CEKISME",
                            "Kaynak '%s' uzerinde yuksek cekisme: %d is parcacigi ayni anda bekliyor.",
                            dd->resource_names[r], waiters_per_res[r]);
            }
        }

        if (blocked_count > 0 && blocked_count == dd->thread_count) {
            /* Tüm iş parçacıkları aynı anda uzun süredir bloke -> Tampon düzeyinde tıkanma! */
            dd->buffer_stall_detections++;
            if (dd->metrics) {
                metrics_record_deadlock(dd->metrics);
            }
            log_message(LOG_LEVEL_DEADLOCK, "DEADLOCK",
                        "TAMPON DUZEYINDE KILITLENME / TAM TIKANMA: Tum %d is parcacigi %.0f ms'den uzun suredir bloke!",
                        blocked_count, BLOCK_WARN_THRESH_MS);
        }
    }
}

static void *monitor_thread_func(void *arg) {
    DeadlockDetector *dd = (DeadlockDetector *)arg;
    int tick_count = 0;

    log_message(LOG_LEVEL_INFO, "MONITOR",
                "Kilitlenme tespit modulu baslatildi (kontrol araligi: %d ms).", MONITOR_INTERVAL_MS);

    while (os_atomic_load(dd->running_flag)) {
        os_sleep_ms(MONITOR_INTERVAL_MS);
        if (!os_atomic_load(dd->running_flag)) break;

        tick_count++;
        double now_ms = get_time_ms();

        os_mutex_lock(&dd->lock);
        check_wait_for_graph(dd);
        check_contention_and_blocks(dd, now_ms, tick_count);
        os_mutex_unlock(&dd->lock);
    }

    log_message(LOG_LEVEL_INFO, "MONITOR",
                "Kilitlenme tespit modulu sonlandirildi (WFG dongu: %ld, Tampon tikanma: %ld).",
                dd->circular_wait_detections, dd->buffer_stall_detections);
    return NULL;
}

int deadlock_start_monitor(DeadlockDetector *dd) {
    if (os_thread_create(&dd->monitor_thread, monitor_thread_func, dd) != 0) {
        fprintf(stderr, "[HATA] Kilitlenme izleme is parcacigi baslatilamadi.\n");
        return -1;
    }
    dd->monitor_started = true;
    return 0;
}

void deadlock_stop_monitor(DeadlockDetector *dd) {
    if (dd->monitor_started) {
        os_thread_join(dd->monitor_thread);
        dd->monitor_started = false;
    }
}
