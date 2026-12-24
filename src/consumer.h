/**
 * @file consumer.h
 * @brief Tüketici (Consumer) ve aktarıcı tüketici (Relay Consumer) iş parçacığı
 *        veri yapısı ve işlev bildirimi.
 */

#ifndef CONSUMER_H
#define CONSUMER_H

#include "config.h"
#include "buffer.h"
#include "deadlock.h"
#include "metrics.h"
#include "common/os_compat.h"

/* Tüketici iş parçacığı argüman yapısı */
typedef struct {
    const ConsumerConfig *cfg;
    BoundedBuffer *input_buffer;
    BoundedBuffer *output_buffer;   /* NULL ise yalnızca tüketici; dolu ise başka tampona da üretir */
    DeadlockDetector *deadlock;
    SystemMetrics *metrics;
    os_atomic_int_t *running_flag;
    int thread_idx;
    bool deadlock_mode;             /* Zıt sırada çift kilit alma modu */
} ConsumerArgs;

/* Tüketici iş parçacığı ana döngüsü */
void *consumer_thread_func(void *arg);

#endif /* CONSUMER_H */
