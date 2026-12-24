/**
 * @file buffer.c
 * @brief Sınırlı Paylaşılan Tampon (Bounded Buffer) gerçeklenmesi.
 */

#include "buffer.h"
#include "common/utils.h"

#include <stdlib.h>
#include <string.h>

#define SEM_WAIT_SLICE_MS  50

int buffer_init(BoundedBuffer *buf, int id_index, const char *name, int capacity) {
    memset(buf, 0, sizeof(BoundedBuffer));
    buf->id_index = id_index;
    strncpy(buf->name, name, MAX_NAME_LEN - 1);
    buf->capacity = capacity;
    buf->items = (int *)calloc((size_t)capacity, sizeof(int));
    if (!buf->items) {
        fprintf(stderr, "[HATA] Tampon '%s' icin bellek ayrilamadi.\n", name);
        return -1;
    }

    os_mutex_init(&buf->mutex);
    if (os_sem_init(&buf->empty_slots, (unsigned int)capacity, (unsigned int)capacity) != 0) {
        free(buf->items);
        os_mutex_destroy(&buf->mutex);
        return -1;
    }
    if (os_sem_init(&buf->filled_slots, 0, (unsigned int)capacity) != 0) {
        free(buf->items);
        os_sem_destroy(&buf->empty_slots);
        os_mutex_destroy(&buf->mutex);
        return -1;
    }

    return 0;
}

void buffer_destroy(BoundedBuffer *buf) {
    if (buf->items) {
        free(buf->items);
        buf->items = NULL;
    }
    os_sem_destroy(&buf->empty_slots);
    os_sem_destroy(&buf->filled_slots);
    os_mutex_destroy(&buf->mutex);
}

int buffer_push(BoundedBuffer *buf, int item, const char *thread_id, int thread_idx,
                DeadlockDetector *dd, SystemMetrics *metrics, os_atomic_int_t *running_flag) {
    double wait_start = get_time_ms();
    bool was_blocked = false;

    /* 1) Boş slot bekle (semafor) */
    if (os_sem_timedwait(&buf->empty_slots, 0) != 0) {
        was_blocked = true;
        deadlock_notify_wait_buffer(dd, thread_idx, buf->id_index, true);
        while (os_atomic_load(running_flag)) {
            if (os_sem_timedwait(&buf->empty_slots, SEM_WAIT_SLICE_MS) == 0) {
                break;
            }
        }
        deadlock_notify_running(dd, thread_idx);
        if (!os_atomic_load(running_flag)) {
            return -1;
        }
    }

    /* 2) Mutex kilidini al (kritik bölge girişi) */
    if (os_mutex_trylock(&buf->mutex) != 0) {
        was_blocked = true;
        deadlock_notify_wait_mutex(dd, thread_idx, buf->id_index);
        os_mutex_lock(&buf->mutex);
    }
    deadlock_notify_acquire_mutex(dd, thread_idx, buf->id_index);

    double wait_ms = get_time_ms() - wait_start;
    if (metrics) {
        metrics_record_wait(metrics, thread_idx, wait_ms, was_blocked);
    }

    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini aldi.",
                thread_id, buf->name);

    /* 3) Kritik bölge: öğeyi dairesel tampona ekle */
    buf->items[buf->tail] = item;
    buf->tail = (buf->tail + 1) % buf->capacity;
    buf->count++;
    int current_count = buf->count;

    /* 4) Mutex kilidini bırak (kritik bölge çıkışı) */
    deadlock_notify_release_mutex(dd, thread_idx, buf->id_index);
    os_mutex_unlock(&buf->mutex);

    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini birakti (doluluk: %d/%d).",
                thread_id, buf->name, current_count, buf->capacity);

    /* 5) Dolu slot semaforunu artır */
    os_sem_post(&buf->filled_slots);
    return 0;
}

int buffer_pop(BoundedBuffer *buf, int *out_item, const char *thread_id, int thread_idx,
               DeadlockDetector *dd, SystemMetrics *metrics, os_atomic_int_t *running_flag) {
    double wait_start = get_time_ms();
    bool was_blocked = false;

    /* 1) Dolu slot bekle (semafor) */
    if (os_sem_timedwait(&buf->filled_slots, 0) != 0) {
        was_blocked = true;
        deadlock_notify_wait_buffer(dd, thread_idx, buf->id_index, false);
        while (os_atomic_load(running_flag)) {
            if (os_sem_timedwait(&buf->filled_slots, SEM_WAIT_SLICE_MS) == 0) {
                break;
            }
        }
        deadlock_notify_running(dd, thread_idx);
        if (!os_atomic_load(running_flag)) {
            return -1;
        }
    }

    /* 2) Mutex kilidini al */
    if (os_mutex_trylock(&buf->mutex) != 0) {
        was_blocked = true;
        deadlock_notify_wait_mutex(dd, thread_idx, buf->id_index);
        os_mutex_lock(&buf->mutex);
    }
    deadlock_notify_acquire_mutex(dd, thread_idx, buf->id_index);

    double wait_ms = get_time_ms() - wait_start;
    if (metrics) {
        metrics_record_wait(metrics, thread_idx, wait_ms, was_blocked);
    }

    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini aldi.",
                thread_id, buf->name);

    /* 3) Kritik bölge: öğeyi dairesel tampondan çıkar */
    int item = buf->items[buf->head];
    buf->head = (buf->head + 1) % buf->capacity;
    buf->count--;
    int current_count = buf->count;

    /* 4) Mutex kilidini bırak */
    deadlock_notify_release_mutex(dd, thread_idx, buf->id_index);
    os_mutex_unlock(&buf->mutex);

    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini birakti (doluluk: %d/%d).",
                thread_id, buf->name, current_count, buf->capacity);

    /* 5) Boş slot semaforunu artır */
    os_sem_post(&buf->empty_slots);

    if (out_item) {
        *out_item = item;
    }
    return 0;
}

int buffer_transfer_locked_pair(BoundedBuffer *src, BoundedBuffer *dst,
                                int process_ms, const char *thread_id, int thread_idx,
                                DeadlockDetector *dd, SystemMetrics *metrics,
                                os_atomic_int_t *running_flag) {
    double wait_start = get_time_ms();
    bool was_blocked = false;

    /* Önce kaynak tamponun kilidini al */
    if (os_mutex_trylock(&src->mutex) != 0) {
        was_blocked = true;
        deadlock_notify_wait_mutex(dd, thread_idx, src->id_index);
        while (os_atomic_load(running_flag)) {
            if (os_mutex_trylock(&src->mutex) == 0) {
                break;
            }
            if (deadlock_check_and_clear_abort(dd, thread_idx)) {
                deadlock_notify_cancel_wait(dd, thread_idx);
                if (metrics) {
                    metrics_record_wait(metrics, thread_idx, get_time_ms() - wait_start, true);
                    metrics_record_recovery(metrics);
                }
                return 1;
            }
            os_sleep_ms(5);
        }
        if (!os_atomic_load(running_flag)) {
            deadlock_notify_cancel_wait(dd, thread_idx);
            return -1;
        }
    }
    deadlock_notify_acquire_mutex(dd, thread_idx, src->id_index);
    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini aldi (cift kilit 1/2).",
                thread_id, src->name);

    /* Zıt sırada kilit çakışmasını tetiklemek için işlem süresinin yarısı kadar bekle */
    os_sleep_ms((unsigned int)(process_ms > 1 ? process_ms / 2 : 1));

    /* İkinci (hedef) tamponun kilidini almaya çalış — gerçek döngüsel bekleme burada oluşur */
    if (os_mutex_trylock(&dst->mutex) != 0) {
        was_blocked = true;
        deadlock_notify_wait_mutex(dd, thread_idx, dst->id_index);
        while (os_atomic_load(running_flag)) {
            if (os_mutex_trylock(&dst->mutex) == 0) {
                break;
            }
            /* Kilitlenme izleyici döngüyü yakalayıp bu iş parçacığını kurban seçtiyse geri çekil */
            if (deadlock_check_and_clear_abort(dd, thread_idx)) {
                deadlock_notify_cancel_wait(dd, thread_idx);
                deadlock_notify_release_mutex(dd, thread_idx, src->id_index);
                os_mutex_unlock(&src->mutex);
                log_message(LOG_LEVEL_DEADLOCK, "KURTARMA",
                            "Is parcacigi %s kilitlenmeyi cozmek icin %s_mutex kilidini birakti.",
                            thread_id, src->name);
                if (metrics) {
                    metrics_record_wait(metrics, thread_idx, get_time_ms() - wait_start, true);
                    metrics_record_recovery(metrics);
                }
                /* Kısa rastgele/kimlik tabanlı geri çekilme (backoff) */
                os_sleep_ms((unsigned int)(20 + (thread_idx % 5) * 15));
                return 1;
            }
            os_sleep_ms(5);
        }
        if (!os_atomic_load(running_flag)) {
            deadlock_notify_cancel_wait(dd, thread_idx);
            deadlock_notify_release_mutex(dd, thread_idx, src->id_index);
            os_mutex_unlock(&src->mutex);
            return -1;
        }
    }
    deadlock_notify_acquire_mutex(dd, thread_idx, dst->id_index);
    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini aldi (cift kilit 2/2).",
                thread_id, dst->name);

    if (metrics) {
        metrics_record_wait(metrics, thread_idx, get_time_ms() - wait_start, was_blocked);
    }

    /* Her iki kilit de elimizde: kaynakta öğe ve hedefte yer varsa aktar */
    bool transferred = false;
    int item = 0;
    if (src->count > 0 && dst->count < dst->capacity) {
        /* Semaforları senkron tutarak aktar */
        if (os_sem_timedwait(&src->filled_slots, 0) == 0) {
            if (os_sem_timedwait(&dst->empty_slots, 0) == 0) {
                item = src->items[src->head];
                src->head = (src->head + 1) % src->capacity;
                src->count--;

                dst->items[dst->tail] = item + 1;
                dst->tail = (dst->tail + 1) % dst->capacity;
                dst->count++;

                os_sem_post(&src->empty_slots);
                os_sem_post(&dst->filled_slots);
                transferred = true;
            } else {
                os_sem_post(&src->filled_slots);
            }
        }
    }

    /* Kilitleri bırak */
    deadlock_notify_release_mutex(dd, thread_idx, dst->id_index);
    os_mutex_unlock(&dst->mutex);
    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini birakti.",
                thread_id, dst->name);

    deadlock_notify_release_mutex(dd, thread_idx, src->id_index);
    os_mutex_unlock(&src->mutex);
    log_message(LOG_LEVEL_SYNC, "SYNC", "Is parcacigi %s, %s_mutex kilidini birakti.",
                thread_id, src->name);

    if (transferred) {
        if (metrics) {
            metrics_record_consume(metrics, thread_idx);
            metrics_record_produce(metrics, thread_idx);
        }
        log_message(LOG_LEVEL_EVENT, "AKTARIM",
                    "Tuketici %s: %s tamponundan %d aldi -> %s tamponuna %d ekledi.",
                    thread_id, src->name, item, dst->name, item + 1);
    }

    os_sleep_ms((unsigned int)(process_ms > 1 ? process_ms / 2 : 1));
    return 0;
}
