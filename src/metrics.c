/**
 * @file metrics.c
 * @brief Performans metrikleri toplama ve raporlama gerçeklenmesi.
 */

#include "metrics.h"
#include "common/utils.h"

#include <stdio.h>
#include <string.h>

void metrics_init(SystemMetrics *m) {
    memset(m, 0, sizeof(SystemMetrics));
    os_mutex_init(&m->lock);
}

void metrics_destroy(SystemMetrics *m) {
    os_mutex_destroy(&m->lock);
}

int metrics_register_thread(SystemMetrics *m, const char *id, bool is_producer) {
    os_mutex_lock(&m->lock);
    int idx = -1;
    if (m->thread_count < MAX_THREADS) {
        idx = m->thread_count++;
        strncpy(m->threads[idx].id, id, MAX_NAME_LEN - 1);
        m->threads[idx].is_producer = is_producer;
    }
    os_mutex_unlock(&m->lock);
    return idx;
}

void metrics_mark_start(SystemMetrics *m) {
    m->start_time_ms = get_time_ms();
    m->start_cpu_ms = get_process_cpu_time_ms();
}

void metrics_mark_end(SystemMetrics *m) {
    m->end_time_ms = get_time_ms();
    m->end_cpu_ms = get_process_cpu_time_ms();
}

void metrics_record_produce(SystemMetrics *m, int thread_idx) {
    os_mutex_lock(&m->lock);
    m->total_produced++;
    if (thread_idx >= 0 && thread_idx < m->thread_count) {
        m->threads[thread_idx].items_produced++;
    }
    os_mutex_unlock(&m->lock);
}

void metrics_record_consume(SystemMetrics *m, int thread_idx) {
    os_mutex_lock(&m->lock);
    m->total_consumed++;
    if (thread_idx >= 0 && thread_idx < m->thread_count) {
        m->threads[thread_idx].items_consumed++;
    }
    os_mutex_unlock(&m->lock);
}

void metrics_record_wait(SystemMetrics *m, int thread_idx, double wait_ms, bool was_blocked) {
    os_mutex_lock(&m->lock);
    if (thread_idx >= 0 && thread_idx < m->thread_count) {
        m->threads[thread_idx].total_wait_ms += wait_ms;
        m->threads[thread_idx].wait_events++;
        if (was_blocked) {
            m->threads[thread_idx].total_block_ms += wait_ms;
            m->threads[thread_idx].contention_count++;
        }
    }
    os_mutex_unlock(&m->lock);
}

void metrics_record_deadlock(SystemMetrics *m) {
    os_mutex_lock(&m->lock);
    m->deadlock_count++;
    os_mutex_unlock(&m->lock);
}

void metrics_record_recovery(SystemMetrics *m) {
    os_mutex_lock(&m->lock);
    m->deadlock_recoveries++;
    os_mutex_unlock(&m->lock);
}

void metrics_print_report(const SystemMetrics *m, FILE *out) {
    if (!out) out = stdout;

    double duration_sec = (m->end_time_ms - m->start_time_ms) / 1000.0;
    if (duration_sec <= 0.001) duration_sec = 0.001;

    double cpu_used_ms = m->end_cpu_ms - m->start_cpu_ms;
    double cpu_usage_pct = (cpu_used_ms / (duration_sec * 1000.0)) * 100.0;

    double total_wait_ms = 0.0;
    long total_wait_events = 0;
    double total_block_ms = 0.0;
    long total_contentions = 0;

    for (int i = 0; i < m->thread_count; i++) {
        total_wait_ms += m->threads[i].total_wait_ms;
        total_wait_events += m->threads[i].wait_events;
        total_block_ms += m->threads[i].total_block_ms;
        total_contentions += m->threads[i].contention_count;
    }

    double avg_wait_ms = (total_wait_events > 0) ? (total_wait_ms / (double)total_wait_events) : 0.0;
    double avg_block_per_thread_ms = (m->thread_count > 0) ? (total_block_ms / (double)m->thread_count) : 0.0;
    double throughput_prod = (double)m->total_produced / duration_sec;
    double throughput_cons = (double)m->total_consumed / duration_sec;
    double deadlock_freq_per_min = (double)m->deadlock_count / (duration_sec / 60.0);

    fprintf(out, "\n============================================================\n");
    fprintf(out, " PERFORMANS DEGERLENDIRME RAPORU\n");
    fprintf(out, "============================================================\n");
    fprintf(out, " Toplam Calisma Suresi         : %.2f sn\n", duration_sec);
    fprintf(out, " Toplam Uretilen Oge           : %ld\n", m->total_produced);
    fprintf(out, " Toplam Tuketilen Oge          : %ld\n", m->total_consumed);
    fprintf(out, " Uretim Verimi (Throughput)    : %.2f oge/sn\n", throughput_prod);
    fprintf(out, " Tuketim Verimi (Throughput)   : %.2f oge/sn\n", throughput_cons);
    fprintf(out, " Ortalama Bekleme Suresi       : %.3f ms (olay basina)\n", avg_wait_ms);
    fprintf(out, " Toplam Bloke Olma Suresi      : %.2f ms (tum is parca.)\n", total_block_ms);
    fprintf(out, " Is Parcacigi Basina Ort. Bloke: %.2f ms (%%%.2f)\n",
            avg_block_per_thread_ms, (avg_block_per_thread_ms / (duration_sec * 1000.0)) * 100.0);
    fprintf(out, " Toplam Kaynak Cekismesi Sayisi: %ld\n", total_contentions);
    fprintf(out, " Tespit Edilen Kilitlenme      : %ld (%.2f kilitlenme/dk)\n",
            m->deadlock_count, deadlock_freq_per_min);
    fprintf(out, " Kilitlenme Kurtarma Sayisi    : %ld\n", m->deadlock_recoveries);
    fprintf(out, " Surec CPU Kullanimi           : %.2f%% (%.2f ms CPU)\n", cpu_usage_pct, cpu_used_ms);
    fprintf(out, "------------------------------------------------------------\n");
    fprintf(out, " %-8s %-10s %8s %8s %10s %10s %8s\n",
            "ID", "Tur", "Uretilen", "Tuketilen", "Ort.Bek(ms)", "Bloke(ms)", "Cekisme");
    fprintf(out, "------------------------------------------------------------\n");
    for (int i = 0; i < m->thread_count; i++) {
        const ThreadMetrics *tm = &m->threads[i];
        double t_avg_wait = (tm->wait_events > 0) ? (tm->total_wait_ms / (double)tm->wait_events) : 0.0;
        fprintf(out, " %-8s %-10s %8ld %8ld %10.3f %10.2f %8ld\n",
                tm->id,
                tm->is_producer ? "Uretici" : "Tuketici",
                tm->items_produced,
                tm->items_consumed,
                t_avg_wait,
                tm->total_block_ms,
                tm->contention_count);
    }
    fprintf(out, "============================================================\n");
}
