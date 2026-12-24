/**
 * @file utils.h
 * @brief Zaman ölçümü, iş parçacığı güvenli (thread-safe) loglama ve
 *        metin işleme yardımcı fonksiyonları.
 */

#ifndef UTILS_H
#define UTILS_H

#include <stdio.h>
#include <stdbool.h>

/* Log seviyeleri */
typedef enum {
    LOG_LEVEL_ERROR = 0,
    LOG_LEVEL_DEADLOCK = 1,
    LOG_LEVEL_INFO = 2,
    LOG_LEVEL_EVENT = 3,
    LOG_LEVEL_SYNC = 4
} LogLevel;

/* Loglama sistemini başlatır (log_file_path NULL ise yalnızca stdout kullanılır) */
int logger_init(const char *log_file_path, bool verbose_console);

/* Loglama sistemini kapatır ve kaynakları serbest bırakır */
void logger_close(void);

/* Zaman damgalı, iş parçacığı güvenli log kaydı yazar */
void log_message(LogLevel level, const char *tag, const char *fmt, ...);

/* Başlangıçtan itibaren geçen süreyi milisaniye (double) olarak döndürür */
double get_time_ms(void);

/* Sürecin toplam CPU süresini (kullanıcı + çekirdek) milisaniye olarak döndürür */
double get_process_cpu_time_ms(void);

/* Metnin başındaki ve sonundaki boşluk karakterlerini temizler */
char *trim_whitespace(char *str);

#endif /* UTILS_H */
