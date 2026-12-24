/**
 * @file consumer.c
 * @brief Tüketici (Consumer) iş parçacığı gerçeklenmesi.
 *
 * Girdi tamponundan öğe alır, belirli bir süre (process_ms) işlemeyi simüle eder.
 * Eğer yapılandırmada bir çıktı tamponu da tanımlanmışsa (örn. B>C3>A), işlenen
 * öğeyi hedef tampona ekler.
 */

#include "consumer.h"
#include "common/utils.h"

void *consumer_thread_func(void *arg) {
    ConsumerArgs *ca = (ConsumerArgs *)arg;

    if (ca->output_buffer != NULL) {
        log_message(LOG_LEVEL_INFO, "TUKETICI",
                    "%s baslatildi -> girdi: %s, cikti: %s, islem suresi: %d ms%s.",
                    ca->cfg->id, ca->input_buffer->name, ca->output_buffer->name,
                    ca->cfg->process_ms, ca->deadlock_mode ? " [CIFT-KILIT MODU]" : "");
    } else {
        log_message(LOG_LEVEL_INFO, "TUKETICI",
                    "%s baslatildi -> girdi: %s, islem suresi: %d ms.",
                    ca->cfg->id, ca->input_buffer->name, ca->cfg->process_ms);
    }

    while (os_atomic_load(ca->running_flag)) {
        /* Kilitlenme deney modunda çift tamponlu aktarıcılar zıt sırada çift kilit alır */
        if (ca->deadlock_mode && ca->output_buffer != NULL && ca->input_buffer != ca->output_buffer) {
            int rc = buffer_transfer_locked_pair(ca->input_buffer, ca->output_buffer,
                                                 ca->cfg->process_ms, ca->cfg->id, ca->thread_idx,
                                                 ca->deadlock, ca->metrics, ca->running_flag);
            if (rc < 0) break;
            continue;
        }

        /* 1) Girdi tamponundan öğe al */
        int item = 0;
        int rc = buffer_pop(ca->input_buffer, &item, ca->cfg->id, ca->thread_idx,
                            ca->deadlock, ca->metrics, ca->running_flag);
        if (rc != 0) {
            break;
        }

        metrics_record_consume(ca->metrics, ca->thread_idx);
        log_message(LOG_LEVEL_EVENT, "TUKETIM",
                    "Tuketici %s <- %s tamponundan oge aldi: %d",
                    ca->cfg->id, ca->input_buffer->name, item);

        /* 2) Hesaplama / işleme süresini sleep ile simüle et */
        if (ca->cfg->process_ms > 0) {
            os_sleep_ms((unsigned int)ca->cfg->process_ms);
        }
        if (!os_atomic_load(ca->running_flag)) {
            break;
        }

        /* 3) Yapılandırılmışsa işlenen öğeyi çıktı tamponuna üret */
        if (ca->output_buffer != NULL) {
            int processed_item = item + 1;
            rc = buffer_push(ca->output_buffer, processed_item, ca->cfg->id, ca->thread_idx,
                             ca->deadlock, ca->metrics, ca->running_flag);
            if (rc != 0) {
                break;
            }
            metrics_record_produce(ca->metrics, ca->thread_idx);
            log_message(LOG_LEVEL_EVENT, "URETIM",
                        "Tuketici %s -> %s tamponuna islenmis oge ekledi: %d",
                        ca->cfg->id, ca->output_buffer->name, processed_item);
        }
    }

    log_message(LOG_LEVEL_INFO, "TUKETICI", "%s sonlandirildi.", ca->cfg->id);
    return NULL;
}
