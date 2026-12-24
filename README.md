# Sakarya Üniversitesi — 2026–2027 Güz İşletim Sistemleri Dönem Projesi

## Çoklu İş Parçacıklı Üretici–Tüketici, Senkronizasyon ve Kilitlenme Tespit Sistemi

Bu proje, C dilinde geliştirilmiş çoklu iş parçacıklı (**multithreaded**) bir **Üretici–Tüketici (Producer–Consumer)**, **Sınırlı Paylaşılan Tampon (Bounded Buffer)**, **Kilitlenme (Deadlock) Tespit** ve **Performans Değerlendirme** sistemidir.

---

## Proje Özellikleri

- **Yapılandırma Dosyası Ayrıştırıcısı (`src/config.c`):** Tampon boyutları (`A[22]`), çalışma süresi (`t:60`), üretici (`P1>A`), tüketici (`A>C1`), aktarıcı/üreten tüketici (`B>C3>A`), zamanlamalar (`P1:10`, `C1:10`) ve satır içi yorumlar (`// ...`) desteklenir.
- **Sınırlı Paylaşılan Tampon (`src/buffer.c`):** Dairesel kuyruk yapısı üzerinde karşılıklı dışlama için **Mutex**, dolu/boş slot denetimi için **iki sayıcı Semafor** (`empty_slots`, `filled_slots`) kullanır.
- **Kilitlenme Tespit Modülü (`src/deadlock.c`):** Arka planda 100 ms aralıkla çalışan izleme iş parçacığı, **Bekleme Grafiği (Wait-for Graph)** üzerinde DFS ile **döngüsel bekleme (circular wait)**, **bloke olmuş iş parçacıkları** ve **kaynak çekişmesi (resource contention)** tespiti yapar.
- **İş Parçacığı Güvenli Loglama (`src/common/utils.c`):** Üretim, tüketim, kilit alma/bırakma ve kilitlenme olaylarını milisaniye hassasiyetinde zaman damgasıyla kaydeder.
- **Performans Metrikleri (`src/metrics.c`):** Verim (throughput), ortalama bekleme süresi, iş parçacığı bloke olma süresi, kaynak çekişmesi sayısı, kilitlenme sıklığı ve süreç CPU kullanımını ölçer.
- **Platform Uyumluluğu (`src/common/os_compat.h`):** Linux/POSIX ortamında doğrudan `pthread` ve `semaphore.h` (`-pthread`), Windows/MinGW ortamında ise Win32 iş parçacığı ve senkronizasyon API'lerini kullanır.

---

## Dizin Yapısı

```text
.
├── Makefile
├── README.md
├── configs/
│   ├── example.cfg           # Ödev dokümanındaki örnek yapılandırma
│   ├── exp1_low_load.cfg     # Deney 1: Düşük yük (60 sn)
│   ├── exp2_high_load.cfg    # Deney 2: Yüksek yük (60 sn)
│   ├── exp3_deadlock.cfg     # Deney 3: Kilitlenme (60 sn)
│   ├── exp4_bottleneck.cfg   # Deney 4: Darboğaz (60 sn)
│   └── exp5_circular.cfg     # Deney 5: Döngüsel Bağımlılık (60 sn)
├── src/
│   ├── main.c
│   ├── config.h / config.c
│   ├── buffer.h / buffer.c
│   ├── producer.h / producer.c
│   ├── consumer.h / consumer.c
│   ├── deadlock.h / deadlock.c
│   ├── metrics.h / metrics.c
│   └── common/
│       ├── os_compat.h
│       ├── utils.h
│       └── utils.c
├── logs/                     # Çalıştırma raporları ve ayrıntılı log çıktıları
└── docs/
    └── REPORT.pdf            # 6-10 sayfalık teknik rapor (kaynak kod içermez)
```

---

## Derleme ve Çalıştırma

### Linux / POSIX
```bash
make
./os_project configs/example.cfg
```

### Windows (MinGW)
```powershell
mingw32-make
.\os_project.exe configs\example.cfg
```

### Komut Satırı Seçenekleri
```text
./os_project <yapilandirma_dosyasi> [--log <log_dosyasi>] [--quiet] [--deadlock-mode]
```
- `--log <dosya>`: Tüm ayrıntılı üretim, tüketim, kilit ve kilitlenme olaylarını belirtilen dosyaya yazar.
- `--quiet`: Konsolda yalnızca başlangıç, bitiş, kilitlenme uyarıları ve özet performans tablosunu gösterir.
- `--deadlock-mode`: Aktarıcı tüketicilerde zıt sırada çift kilit alma modunu etkinleştirir (Deney 3).

### Temizleme
```bash
make clean        # Linux
mingw32-make clean # Windows
```
