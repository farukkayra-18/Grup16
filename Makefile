# Sakarya Üniversitesi - İşletim Sistemleri 2026 Dönem Projesi
# Linux (POSIX pthread/semaphore) ve Windows (MinGW) uyumlu Makefile
# Nesne dosyaları (.o) build/ dizininde üretilir; src/ dizini temiz kalır.

CC       = gcc
CFLAGS   = -std=c11 -O2 -Wall -Wextra -Isrc
BUILD    = build

ifeq ($(OS),Windows_NT)
    TARGET   = os_project.exe
    LDFLAGS  =
    MKDIR_P  = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)"
    RM_BUILD = if exist "$(BUILD)" rmdir /S /Q "$(BUILD)"
    RM_BIN   = if exist "$(TARGET)" del /Q /F "$(TARGET)"
else
    TARGET   = os_project
    LDFLAGS  = -pthread
    MKDIR_P  = mkdir -p $1
    RM_BUILD = rm -rf $(BUILD)
    RM_BIN   = rm -f $(TARGET)
endif

SRCS = src/main.c \
       src/config.c \
       src/buffer.c \
       src/producer.c \
       src/consumer.c \
       src/deadlock.c \
       src/metrics.c \
       src/common/utils.c

OBJS = $(patsubst src/%.c,$(BUILD)/%.o,$(SRCS))

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

$(BUILD)/%.o: src/%.c
	@$(call MKDIR_P,$(dir $@))
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	$(RM_BUILD)
	$(RM_BIN)

run: $(TARGET)
	./$(TARGET) configs/example.cfg --quiet
