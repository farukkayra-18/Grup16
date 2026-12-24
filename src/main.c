/**
 * @file main.c
 * @brief İşletim Sistemleri Dönem Projesi ana giriş noktası.
 *
 * Kullanım:
 *   ./os_project <yapilandirma_dosyasi> [--log <log_dosyasi>] [--quiet] [--deadlock-mode]
 *
 * Akış:
 *  1) Komut satırı argümanlarını ve yapılandırma dosyasını ayrıştırır.
 *  2) Paylaşılan sınırlı tamponları, metrik toplayıcıyı ve kilitlenme tespit modülünü başlatır.
 *  3) Tüm üretici, tüketici ve izleme iş parçacıklarını oluşturur.
 *  4) Yapılandırmada belirtilen t saniye boyunca sistemi çalıştırır.
 *  5) Tüm iş parçacıklarını güvenli biçimde sonlandırır ve performans raporunu yazdırır.
 */

#include "config.h"
#include "buffer.h"
#include "producer.h"
#include "consumer.h"
#include "deadlock.h"
#include "metrics.h"
#include "common/os_compat.h"
#include "common/utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

static void print_usage(const char *prog) {
    printf("Kullanim:\n");
    printf("  %s <yapilandirma_dosyasi> [secenekler]\n\n", prog);
    printf("Secenekler:\n");
    printf("  --log <dosya>     Tum ayrintili loglari dosyaya yazar\n");
    printf("  --quiet           Konsolda yalnizca ozet ve kilitlenme olaylarini gosterir\n");
    printf("  --deadlock-mode   Aktarici tuketicilerde zit sirada cift kilit modunu acar\n");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char *config_path = argv[1];
    const char *log_path = NULL;
    bool verbose_console = true;
    bool cli_deadlock_mode = false;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
            log_path = argv[++i];
        } else if (strcmp(argv[i], "--quiet") == 0) {
            verbose_console = false;
        } else if (strcmp(argv[i], "--deadlock-mode") == 0) {
            cli_deadlock_mode = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "[UYARI] Bilinmeyen secenek yoksayildi: %s\n", argv[i]);
        }
    }

    /* 1) Yapılandırma dosyasını ayrıştır */
    SystemConfig cfg;
    if (config_parse_file(config_path, &cfg) != 0) {
        return 1;
    }
    if (cli_deadlock_mode) {
        cfg.deadlock_mode = true;
    }

    config_print_summary(&cfg);

    /* 2) Loglama sistemini başlat */
    if (logger_init(log_path, verbose_console) != 0) {
        return 1;
    }

    /* 3) Tamponları oluştur */
    BoundedBuffer buffers[MAX_BUFFERS];
    for (int i = 0; i < cfg.buffer_count; i++) {
        if (buffer_init(&buffers[i], i, cfg.buffers[i].name, cfg.buffers[i].capacity) != 0) {
            for (int j = 0; j < i; j++) buffer_destroy(&buffers[j]);
            logger_close();
            return 1;
        }
    }

    /* 4) Metrik ve kilitlenme tespit modüllerini başlat */
    os_atomic_int_t running_flag = 1;
    SystemMetrics metrics;
    metrics_init(&metrics);

    DeadlockDetector detector;
    deadlock_init(&detector, &cfg, &metrics, &running_flag);

    /* 5) İş parçacıklarını hazırla ve başlat */
    os_thread_t prod_threads[MAX_PRODUCERS];
    ProducerArgs prod_args[MAX_PRODUCERS];

    os_thread_t cons_threads[MAX_CONSUMERS];
    ConsumerArgs cons_args[MAX_CONSUMERS];

    for (int i = 0; i < cfg.producer_count; i++) {
        int tidx = metrics_register_thread(&metrics, cfg.producers[i].id, true);
        deadlock_register_thread(&detector, tidx, cfg.producers[i].id);

        prod_args[i].cfg = &cfg.producers[i];
        prod_args[i].target_buffer = &buffers[cfg.producers[i].target_buffer_idx];
        prod_args[i].deadlock = &detector;
        prod_args[i].metrics = &metrics;
        prod_args[i].running_flag = &running_flag;
        prod_args[i].thread_idx = tidx;
        prod_args[i].producer_seed = i + 1;
    }

    for (int i = 0; i < cfg.consumer_count; i++) {
        int tidx = metrics_register_thread(&metrics, cfg.consumers[i].id, false);
        deadlock_register_thread(&detector, tidx, cfg.consumers[i].id);

        cons_args[i].cfg = &cfg.consumers[i];
        cons_args[i].input_buffer = &buffers[cfg.consumers[i].input_buffer_idx];
        cons_args[i].output_buffer = cfg.consumers[i].has_output
                                     ? &buffers[cfg.consumers[i].output_buffer_idx] : NULL;
        cons_args[i].deadlock = &detector;
        cons_args[i].metrics = &metrics;
        cons_args[i].running_flag = &running_flag;
        cons_args[i].thread_idx = tidx;
        cons_args[i].deadlock_mode = cfg.deadlock_mode;
    }

    log_message(LOG_LEVEL_INFO, "SISTEM",
                "Simulasyon baslatiliyor (%d uretici, %d tuketici, sure: %d sn).",
                cfg.producer_count, cfg.consumer_count, cfg.duration_sec);

    metrics_mark_start(&metrics);
    deadlock_start_monitor(&detector);

    for (int i = 0; i < cfg.producer_count; i++) {
        if (os_thread_create(&prod_threads[i], producer_thread_func, &prod_args[i]) != 0) {
            fprintf(stderr, "[HATA] Uretici is parcacigi olusturulamadi: %s\n", cfg.producers[i].id);
        }
    }

    for (int i = 0; i < cfg.consumer_count; i++) {
        if (os_thread_create(&cons_threads[i], consumer_thread_func, &cons_args[i]) != 0) {
            fprintf(stderr, "[HATA] Tuketici is parcacigi olusturulamadi: %s\n", cfg.consumers[i].id);
        }
    }

    /* 6) Belirtilen çalışma süresi (t saniye) boyunca bekle */
    for (int s = 0; s < cfg.duration_sec; s++) {
        os_sleep_ms(1000);
    }

    /* 7) Güvenli kapanış sinyali gönder ve iş parçacıklarının bitmesini bekle */
    log_message(LOG_LEVEL_INFO, "SISTEM", "Calisma suresi doldu. Is parcaciklari durduruluyor...");
    os_atomic_store(&running_flag, 0);

    for (int i = 0; i < cfg.producer_count; i++) {
        os_thread_join(prod_threads[i]);
    }
    for (int i = 0; i < cfg.consumer_count; i++) {
        os_thread_join(cons_threads[i]);
    }
    deadlock_stop_monitor(&detector);

    metrics_mark_end(&metrics);

    /* 8) Performans raporunu yazdır */
    metrics_print_report(&metrics, stdout);

    /* 9) Kaynakları temizle */
    for (int i = 0; i < cfg.buffer_count; i++) {
        buffer_destroy(&buffers[i]);
    }
    deadlock_destroy(&detector);
    metrics_destroy(&metrics);
    logger_close();

    return 0;
}
