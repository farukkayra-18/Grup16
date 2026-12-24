/**
 * @file metrics.h
 * @brief Performans metrikleri (verim, ortalama bekleme süresi, bloke olma süresi,
 *        kilitlenme sıklığı, CPU kullanımı) toplama ve raporlama modülü.
 */

#ifndef METRICS_H
#define METRICS_H

#include "common/os_compat.h"
#include "config.h"

#include <stdio.h>

#define MAX_THREADS (MAX_PRODUCERS + MAX_CONSUMERS)

/* Tek bir iş parçacığına ait performans istatistikleri */
typedef struct {
    char id[MAX_NAME_LEN];
    bool is_producer;
    long items_produced;
    long items_consumed;
    double total_wait_ms;        /* Kilit + tampon bekleme toplam süresi */
    long wait_events;            /* Bekleme olayı sayısı */
    double total_block_ms;       /* Bloke olunan toplam süre (tampon dolu/boş veya kilit çekişmesi) */
    long contention_count;       /* Kaynak çekişmesi (anında alınamayan kilit/tampon) sayısı */
} ThreadMetrics;

/* Sistem geneli performans metrikleri */
typedef struct {
    os_mutex_t lock;
    ThreadMetrics threads[MAX_THREADS];
    int thread_count;

    long total_produced;
    long total_consumed;
    long deadlock_count;
    long deadlock_recoveries;

    double start_time_ms;
    double end_time_ms;
    double start_cpu_ms;
    double end_cpu_ms;
} SystemMetrics;

/* Metrik sistemini başlatır */
void metrics_init(SystemMetrics *m);

/* Metrik sistemini sonlandırır ve kaynakları serbest bırakır */
void metrics_destroy(SystemMetrics *m);

/* Yeni iş parçacığını metrik tablosuna kaydeder ve indeksini döndürür */
int metrics_register_thread(SystemMetrics *m, const char *id, bool is_producer);

/* Ölçüm başlangıç zaman damgasını kaydeder */
void metrics_mark_start(SystemMetrics *m);

/* Ölçüm bitiş zaman damgasını kaydeder */
void metrics_mark_end(SystemMetrics *m);

/* Üretim/tüketim/bekleme/bloke kayıt fonksiyonları */
void metrics_record_produce(SystemMetrics *m, int thread_idx);
void metrics_record_consume(SystemMetrics *m, int thread_idx);
void metrics_record_wait(SystemMetrics *m, int thread_idx, double wait_ms, bool was_blocked);
void metrics_record_deadlock(SystemMetrics *m);
void metrics_record_recovery(SystemMetrics *m);

/* Özet performans raporunu hem ekrana hem de isteğe bağlı dosyaya yazdırır */
void metrics_print_report(const SystemMetrics *m, FILE *out);

#endif /* METRICS_H */
