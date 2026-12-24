/**
 * @file config.h
 * @brief Yapılandırma dosyası (configuration file) veri yapıları ve ayrıştırıcı bildirimi.
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

#define MAX_BUFFERS     16
#define MAX_PRODUCERS   64
#define MAX_CONSUMERS   64
#define MAX_NAME_LEN    32

/* Tampon yapılandırması (örn. A[22]) */
typedef struct {
    char name[MAX_NAME_LEN];
    int capacity;
} BufferConfig;

/* Üretici yapılandırması (örn. P1>A ve P1:2) */
typedef struct {
    char id[MAX_NAME_LEN];
    char target_buffer[MAX_NAME_LEN];
    int target_buffer_idx;
    int interval_ms;
} ProducerConfig;

/* Tüketici yapılandırması (örn. A>C1, B>C3>A ve C1:2) */
typedef struct {
    char id[MAX_NAME_LEN];
    char input_buffer[MAX_NAME_LEN];
    int input_buffer_idx;
    bool has_output;
    char output_buffer[MAX_NAME_LEN];
    int output_buffer_idx;
    int process_ms;
} ConsumerConfig;

/* Tüm sistem yapılandırması */
typedef struct {
    BufferConfig buffers[MAX_BUFFERS];
    int buffer_count;

    ProducerConfig producers[MAX_PRODUCERS];
    int producer_count;

    ConsumerConfig consumers[MAX_CONSUMERS];
    int consumer_count;

    int duration_sec;       /* Çalışma süresi (t:XX) */
    bool deadlock_mode;     /* Yapay kilitlenme modu (mode:deadlock veya --deadlock-mode) */
} SystemConfig;

/**
 * @brief Verilen yapılandırma dosyasını okur ve SystemConfig yapısını doldurur.
 * @param filepath Yapılandırma dosyasının yolu
 * @param cfg Çıktı yapılandırma yapısı
 * @return 0 başarılı, -1 hata durumunda
 */
int config_parse_file(const char *filepath, SystemConfig *cfg);

/**
 * @brief Ayrıştırılan yapılandırma özetini ekrana yazdırır.
 */
void config_print_summary(const SystemConfig *cfg);

#endif /* CONFIG_H */
