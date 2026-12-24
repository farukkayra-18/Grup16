/**
 * @file config.c
 * @brief Yapılandırma dosyası ayrıştırıcısı (Configuration Parser) gerçeklenmesi.
 *
 * Desteklenen satır biçimleri:
 *   A[22]          -> Paylaşılan A tamponu, kapasite 22
 *   t:60           -> Çalışma süresi 60 saniye
 *   mode:deadlock  -> Çift kilitli yapay kilitlenme modu (isteğe bağlı)
 *   P1>A           -> P1 üreticisi A tamponuna üretir
 *   A>C1           -> C1 tüketicisi A tamponundan tüketir
 *   B>C3>A         -> C3 tüketicisi B'den tüketir, A'ya üretir
 *   P1:10          -> P1 her 10 ms'de bir üretir
 *   C1:10          -> C1 tüketim sonrası 10 ms işler
 *   // yorum       -> Satır içi veya tam satır yorumlar yoksayılır
 */

#include "config.h"
#include "common/utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int find_buffer_index(const SystemConfig *cfg, const char *name) {
    for (int i = 0; i < cfg->buffer_count; i++) {
        if (strcmp(cfg->buffers[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int find_producer_index(const SystemConfig *cfg, const char *id) {
    for (int i = 0; i < cfg->producer_count; i++) {
        if (strcmp(cfg->producers[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static int find_consumer_index(const SystemConfig *cfg, const char *id) {
    for (int i = 0; i < cfg->consumer_count; i++) {
        if (strcmp(cfg->consumers[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

int config_parse_file(const char *filepath, SystemConfig *cfg) {
    if (!filepath || !cfg) return -1;

    memset(cfg, 0, sizeof(SystemConfig));
    cfg->duration_sec = 20; /* Varsayılan süre */
    cfg->deadlock_mode = false;

    FILE *fp = fopen(filepath, "r");
    if (!fp) {
        fprintf(stderr, "[HATA] Yapilandirma dosyasi acilamadi: %s\n", filepath);
        return -1;
    }

    char raw_line[256];
    int line_no = 0;

    while (fgets(raw_line, sizeof(raw_line), fp) != NULL) {
        line_no++;

        /* '//' ile başlayan yorumları kırp */
        char *comment = strstr(raw_line, "//");
        if (comment) {
            *comment = '\0';
        }

        char *line = trim_whitespace(raw_line);
        if (line[0] == '\0') {
            continue;
        }

        /* 1) Tampon tanımı: AD[KAPASITE] */
        char *lbracket = strchr(line, '[');
        char *rbracket = strchr(line, ']');
        if (lbracket && rbracket && rbracket > lbracket) {
            if (cfg->buffer_count >= MAX_BUFFERS) {
                fprintf(stderr, "[HATA] Satir %d: Maksimum tampon sayisi asildi (%d)\n", line_no, MAX_BUFFERS);
                fclose(fp);
                return -1;
            }
            *lbracket = '\0';
            *rbracket = '\0';
            char *bname = trim_whitespace(line);
            char *bcap_str = trim_whitespace(lbracket + 1);
            int cap = atoi(bcap_str);

            if (bname[0] == '\0' || cap <= 0) {
                fprintf(stderr, "[HATA] Satir %d: Gecersiz tampon tanimi.\n", line_no);
                fclose(fp);
                return -1;
            }
            if (find_buffer_index(cfg, bname) >= 0) {
                fprintf(stderr, "[HATA] Satir %d: Tampon '%s' birden fazla tanimlandi.\n", line_no, bname);
                fclose(fp);
                return -1;
            }

            BufferConfig *bc = &cfg->buffers[cfg->buffer_count++];
            strncpy(bc->name, bname, MAX_NAME_LEN - 1);
            bc->capacity = cap;
            continue;
        }

        /* 2) Akış/bağlantı tanımı: '>' içeren satırlar (P1>A, A>C1, B>C3>A) */
        char *gt1 = strchr(line, '>');
        if (gt1 != NULL) {
            char *gt2 = strchr(gt1 + 1, '>');
            if (gt2 != NULL) {
                /* 3 parçalı bağlantı: IN_BUF > CONSUMER_ID > OUT_BUF */
                *gt1 = '\0';
                *gt2 = '\0';
                char *in_buf = trim_whitespace(line);
                char *cid = trim_whitespace(gt1 + 1);
                char *out_buf = trim_whitespace(gt2 + 1);

                if (cfg->consumer_count >= MAX_CONSUMERS) {
                    fprintf(stderr, "[HATA] Satir %d: Maksimum tuketici sayisi asildi.\n", line_no);
                    fclose(fp);
                    return -1;
                }
                int idx = find_consumer_index(cfg, cid);
                ConsumerConfig *cc = (idx >= 0) ? &cfg->consumers[idx] : &cfg->consumers[cfg->consumer_count++];
                strncpy(cc->id, cid, MAX_NAME_LEN - 1);
                strncpy(cc->input_buffer, in_buf, MAX_NAME_LEN - 1);
                cc->has_output = true;
                strncpy(cc->output_buffer, out_buf, MAX_NAME_LEN - 1);
                if (cc->process_ms == 0) cc->process_ms = 10;
            } else {
                /* 2 parçalı bağlantı: P1>A veya A>C1 */
                *gt1 = '\0';
                char *left = trim_whitespace(line);
                char *right = trim_whitespace(gt1 + 1);

                /* Sol taraf bilinen bir tamponsa: BUF > CONSUMER */
                if (find_buffer_index(cfg, left) >= 0) {
                    if (cfg->consumer_count >= MAX_CONSUMERS) {
                        fprintf(stderr, "[HATA] Satir %d: Maksimum tuketici sayisi asildi.\n", line_no);
                        fclose(fp);
                        return -1;
                    }
                    int idx = find_consumer_index(cfg, right);
                    ConsumerConfig *cc = (idx >= 0) ? &cfg->consumers[idx] : &cfg->consumers[cfg->consumer_count++];
                    strncpy(cc->id, right, MAX_NAME_LEN - 1);
                    strncpy(cc->input_buffer, left, MAX_NAME_LEN - 1);
                    cc->has_output = false;
                    cc->output_buffer[0] = '\0';
                    if (cc->process_ms == 0) cc->process_ms = 10;
                } else {
                    /* Aksi halde: PRODUCER > BUF */
                    if (cfg->producer_count >= MAX_PRODUCERS) {
                        fprintf(stderr, "[HATA] Satir %d: Maksimum uretici sayisi asildi.\n", line_no);
                        fclose(fp);
                        return -1;
                    }
                    int idx = find_producer_index(cfg, left);
                    ProducerConfig *pc = (idx >= 0) ? &cfg->producers[idx] : &cfg->producers[cfg->producer_count++];
                    strncpy(pc->id, left, MAX_NAME_LEN - 1);
                    strncpy(pc->target_buffer, right, MAX_NAME_LEN - 1);
                    if (pc->interval_ms == 0) pc->interval_ms = 10;
                }
            }
            continue;
        }

        /* 3) Anahtar:Değer satırları (t:20, mode:deadlock, P1:2, C1:2) */
        char *colon = strchr(line, ':');
        if (colon != NULL) {
            *colon = '\0';
            char *key = trim_whitespace(line);
            char *val = trim_whitespace(colon + 1);

            if (strcmp(key, "t") == 0) {
                cfg->duration_sec = atoi(val);
                if (cfg->duration_sec <= 0) {
                    fprintf(stderr, "[HATA] Satir %d: Gecersiz calisma suresi: %s\n", line_no, val);
                    fclose(fp);
                    return -1;
                }
            } else if (strcmp(key, "mode") == 0) {
                if (strcmp(val, "deadlock") == 0) {
                    cfg->deadlock_mode = true;
                }
            } else {
                int ms = atoi(val);
                if (ms < 0) {
                    fprintf(stderr, "[HATA] Satir %d: Negatif zamanlama degeri: %s\n", line_no, val);
                    fclose(fp);
                    return -1;
                }
                int pidx = find_producer_index(cfg, key);
                int cidx = find_consumer_index(cfg, key);
                if (pidx >= 0) {
                    cfg->producers[pidx].interval_ms = ms;
                } else if (cidx >= 0) {
                    cfg->consumers[cidx].process_ms = ms;
                } else {
                    fprintf(stderr, "[UYARI] Satir %d: Tanimlanmamis is parcacigi zamanlamasi yoksayildi: %s\n",
                            line_no, key);
                }
            }
            continue;
        }

        fprintf(stderr, "[UYARI] Satir %d anlasilamadi ve atlandi: %s\n", line_no, line);
    }

    fclose(fp);

    /* Doğrulama aşaması */
    if (cfg->buffer_count == 0) {
        fprintf(stderr, "[HATA] Yapilandirmada hic tampon tanimlanmamis.\n");
        return -1;
    }

    int total_threads = cfg->producer_count + cfg->consumer_count;
    if (total_threads < 3) {
        fprintf(stderr, "[HATA] Yapilandirmada en az 3 is parcacigi bulunmalidir (bulunan: %d).\n", total_threads);
        return -1;
    }

    /* Tampon indekslerini çözümle */
    for (int i = 0; i < cfg->producer_count; i++) {
        int bidx = find_buffer_index(cfg, cfg->producers[i].target_buffer);
        if (bidx < 0) {
            fprintf(stderr, "[HATA] Uretici '%s' gecersiz tampona bagli: '%s'\n",
                    cfg->producers[i].id, cfg->producers[i].target_buffer);
            return -1;
        }
        cfg->producers[i].target_buffer_idx = bidx;
    }

    for (int i = 0; i < cfg->consumer_count; i++) {
        int in_idx = find_buffer_index(cfg, cfg->consumers[i].input_buffer);
        if (in_idx < 0) {
            fprintf(stderr, "[HATA] Tuketici '%s' gecersiz girdi tamponuna bagli: '%s'\n",
                    cfg->consumers[i].id, cfg->consumers[i].input_buffer);
            return -1;
        }
        cfg->consumers[i].input_buffer_idx = in_idx;

        if (cfg->consumers[i].has_output) {
            int out_idx = find_buffer_index(cfg, cfg->consumers[i].output_buffer);
            if (out_idx < 0) {
                fprintf(stderr, "[HATA] Tuketici '%s' gecersiz cikti tamponuna bagli: '%s'\n",
                        cfg->consumers[i].id, cfg->consumers[i].output_buffer);
                return -1;
            }
            cfg->consumers[i].output_buffer_idx = out_idx;
        } else {
            cfg->consumers[i].output_buffer_idx = -1;
        }
    }

    return 0;
}

void config_print_summary(const SystemConfig *cfg) {
    printf("============================================================\n");
    printf(" YAPILANDIRMA OZETI\n");
    printf("============================================================\n");
    printf(" Calisma Suresi   : %d saniye\n", cfg->duration_sec);
    printf(" Kilitlenme Modu  : %s\n", cfg->deadlock_mode ? "AKTIF (Zit Sira Cift Kilit)" : "NORMAL");
    printf(" Tamponlar (%d)    : ", cfg->buffer_count);
    for (int i = 0; i < cfg->buffer_count; i++) {
        printf("%s[%d]%s", cfg->buffers[i].name, cfg->buffers[i].capacity,
               (i + 1 < cfg->buffer_count) ? ", " : "\n");
    }
    printf(" Ureticiler (%d)   : ", cfg->producer_count);
    for (int i = 0; i < cfg->producer_count; i++) {
        printf("%s->%s(%dms)%s", cfg->producers[i].id, cfg->producers[i].target_buffer,
               cfg->producers[i].interval_ms, (i + 1 < cfg->producer_count) ? ", " : "\n");
    }
    printf(" Tuketiciler (%d)  : ", cfg->consumer_count);
    for (int i = 0; i < cfg->consumer_count; i++) {
        if (cfg->consumers[i].has_output) {
            printf("%s->%s->%s(%dms)", cfg->consumers[i].input_buffer,
                   cfg->consumers[i].id, cfg->consumers[i].output_buffer,
                   cfg->consumers[i].process_ms);
        } else {
            printf("%s->%s(%dms)", cfg->consumers[i].input_buffer,
                   cfg->consumers[i].id, cfg->consumers[i].process_ms);
        }
        printf("%s", (i + 1 < cfg->consumer_count) ? ", " : "\n");
    }
    printf("============================================================\n");
}
