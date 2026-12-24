/**
 * @file buffer.h
 * @brief Sınırlı Paylaşılan Tampon (Bounded Buffer) veri yapısı ve işlev bildirimleri.
 *
 * Karşılıklı dışlama için Mutex, dolu/boş slot kontrolü için iki sayıcı Semafor
 * (empty_slots ve filled_slots) kullanır.
 */

#ifndef BUFFER_H
#define BUFFER_H

#include "common/os_compat.h"
#include "config.h"
#include "deadlock.h"
#include "metrics.h"

#include <stdbool.h>

typedef struct {
    int id_index;                 /* Tampon indeksi (0..buffer_count-1) */
    char name[MAX_NAME_LEN];      /* Tampon adı (A, B, ...) */
    int *items;                   /* Dairesel kuyruk dizisi */
    int capacity;                 /* Maksimum kapasite */
    int head;                     /* Çıkarma indeksi */
    int tail;                     /* Ekleme indeksi */
    int count;                    /* Anlık öğe sayısı */

    os_mutex_t mutex;             /* Kritik bölge koruması (karşılıklı dışlama) */
    os_sem_t empty_slots;         /* Boş yer sayacı semaforu */
    os_sem_t filled_slots;        /* Dolu yer sayacı semaforu */
} BoundedBuffer;

/* Tamponu başlatır ve bellek ayırır */
int buffer_init(BoundedBuffer *buf, int id_index, const char *name, int capacity);

/* Tampon kaynaklarını serbest bırakır */
void buffer_destroy(BoundedBuffer *buf);

/**
 * @brief Tampona öğe ekler (tampon doluysa boş yer açılana kadar bekler).
 * @return 0 başarılı, -1 çalışma durdurulduğundan iptal edildi
 */
int buffer_push(BoundedBuffer *buf, int item, const char *thread_id, int thread_idx,
                DeadlockDetector *dd, SystemMetrics *metrics, os_atomic_int_t *running_flag);

/**
 * @brief Tampondan öğe alır (tampon boşsa veri gelene kadar bekler).
 * @return 0 başarılı, -1 çalışma durdurulduğundan iptal edildi
 */
int buffer_pop(BoundedBuffer *buf, int *out_item, const char *thread_id, int thread_idx,
               DeadlockDetector *dd, SystemMetrics *metrics, os_atomic_int_t *running_flag);

/**
 * @brief Kilitlenme deneyi (mode:deadlock) için iki tamponun mutex kilidini
 *        sıralı olarak alıp veri aktarımı yapmaya çalışır (zıt sırada kilit alma).
 * @return 0 aktarım başarılı, 1 kilitlenme kurtarma nedeniyle geri çekildi, -1 durduruldu
 */
int buffer_transfer_locked_pair(BoundedBuffer *src, BoundedBuffer *dst,
                                int process_ms, const char *thread_id, int thread_idx,
                                DeadlockDetector *dd, SystemMetrics *metrics,
                                os_atomic_int_t *running_flag);

#endif /* BUFFER_H */
