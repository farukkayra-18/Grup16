/**
 * @file producer.c
 * @brief Üretici (Producer) iş parçacığı gerçeklenmesi.
 *
 * Belirli aralıklarla (interval_ms) tamsayı öğeler üretir ve hedef sınırlı
 * tampona (bounded buffer) senkronize biçimde ekler.
 */

#include "producer.h"
#include "common/utils.h"

void *producer_thread_func(void *arg) {
    ProducerArgs *pa = (ProducerArgs *)arg;
    int seq = pa->producer_seed * 10000;

    log_message(LOG_LEVEL_INFO, "URETICI",
                "%s baslatildi -> hedef tampon: %s, aralik: %d ms.",
                pa->cfg->id, pa->target_buffer->name, pa->cfg->interval_ms);

    while (os_atomic_load(pa->running_flag)) {
        /* Üretim aralığını sleep ile simüle et */
        if (pa->cfg->interval_ms > 0) {
            os_sleep_ms((unsigned int)pa->cfg->interval_ms);
        }
        if (!os_atomic_load(pa->running_flag)) {
            break;
        }

        int item = ++seq;

        /* Öğeyi paylaşılan sınırlı tampona ekle */
        int rc = buffer_push(pa->target_buffer, item, pa->cfg->id, pa->thread_idx,
                             pa->deadlock, pa->metrics, pa->running_flag);
        if (rc != 0) {
            break;
        }

        metrics_record_produce(pa->metrics, pa->thread_idx);
        log_message(LOG_LEVEL_EVENT, "URETIM",
                    "Uretici %s -> %s tamponuna oge ekledi: %d",
                    pa->cfg->id, pa->target_buffer->name, item);
    }

    log_message(LOG_LEVEL_INFO, "URETICI", "%s sonlandirildi.", pa->cfg->id);
    return NULL;
}
