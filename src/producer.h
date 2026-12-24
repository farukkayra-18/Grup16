/**
 * @file producer.h
 * @brief Üretici (Producer) iş parçacığı veri yapısı ve başlatma işlevi.
 */

#ifndef PRODUCER_H
#define PRODUCER_H

#include "config.h"
#include "buffer.h"
#include "deadlock.h"
#include "metrics.h"
#include "common/os_compat.h"

/* Üretici iş parçacığı argüman yapısı */
typedef struct {
    const ProducerConfig *cfg;
    BoundedBuffer *target_buffer;
    DeadlockDetector *deadlock;
    SystemMetrics *metrics;
    os_atomic_int_t *running_flag;
    int thread_idx;
    int producer_seed;
} ProducerArgs;

/* Üretici iş parçacığı ana döngüsü */
void *producer_thread_func(void *arg);

#endif /* PRODUCER_H */
