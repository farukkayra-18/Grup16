/**
 * @file os_compat.h
 * @brief Platformlar arası (Linux/POSIX ve Windows/MinGW) iş parçacığı,
 *        senkronizasyon (mutex, semafor) ve zamanlama soyutlama katmanı.
 *
 * Linux ortamında standart POSIX pthread ve semaphore kütüphanelerini,
 * Windows (MinGW) ortamında ise eşdeğer Win32 API çağrılarını kullanır.
 */

#ifndef OS_COMPAT_H
#define OS_COMPAT_H

#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #include <process.h>

    typedef HANDLE os_thread_t;
    typedef CRITICAL_SECTION os_mutex_t;
    typedef HANDLE os_sem_t;
    typedef DWORD (*os_thread_func_t)(void *);

    static inline int os_mutex_init(os_mutex_t *m) {
        InitializeCriticalSection(m);
        return 0;
    }

    static inline int os_mutex_destroy(os_mutex_t *m) {
        DeleteCriticalSection(m);
        return 0;
    }

    static inline int os_mutex_lock(os_mutex_t *m) {
        EnterCriticalSection(m);
        return 0;
    }

    static inline int os_mutex_trylock(os_mutex_t *m) {
        return TryEnterCriticalSection(m) ? 0 : 1;
    }

    static inline int os_mutex_unlock(os_mutex_t *m) {
        LeaveCriticalSection(m);
        return 0;
    }

    static inline int os_sem_init(os_sem_t *s, unsigned int initial_value, unsigned int max_value) {
        *s = CreateSemaphoreA(NULL, (LONG)initial_value, (LONG)max_value, NULL);
        return (*s != NULL) ? 0 : -1;
    }

    static inline int os_sem_destroy(os_sem_t *s) {
        if (*s != NULL) {
            CloseHandle(*s);
            *s = NULL;
        }
        return 0;
    }

    /* Zaman aşımı ile semafor bekleme: 0 = alındı, 1 = zaman aşımı */
    static inline int os_sem_timedwait(os_sem_t *s, unsigned int timeout_ms) {
        DWORD res = WaitForSingleObject(*s, (DWORD)timeout_ms);
        return (res == WAIT_OBJECT_0) ? 0 : 1;
    }

    static inline int os_sem_post(os_sem_t *s) {
        return ReleaseSemaphore(*s, 1, NULL) ? 0 : -1;
    }

    typedef struct {
        void *(*func)(void *);
        void *arg;
    } os_thread_trampoline_t;

    static DWORD WINAPI os_win_thread_entry(LPVOID param) {
        os_thread_trampoline_t *t = (os_thread_trampoline_t *)param;
        void *(*func)(void *) = t->func;
        void *arg = t->arg;
        HeapFree(GetProcessHeap(), 0, t);
        func(arg);
        return 0;
    }

    static inline int os_thread_create(os_thread_t *thread, void *(*start_routine)(void *), void *arg) {
        os_thread_trampoline_t *t = (os_thread_trampoline_t *)HeapAlloc(
            GetProcessHeap(), 0, sizeof(os_thread_trampoline_t));
        if (!t) return -1;
        t->func = start_routine;
        t->arg = arg;
        *thread = CreateThread(NULL, 0, os_win_thread_entry, t, 0, NULL);
        if (*thread == NULL) {
            HeapFree(GetProcessHeap(), 0, t);
            return -1;
        }
        return 0;
    }

    static inline int os_thread_join(os_thread_t thread) {
        if (thread != NULL) {
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);
        }
        return 0;
    }

    static inline void os_sleep_ms(unsigned int ms) {
        Sleep((DWORD)ms);
    }

    /* Atomik tamsayı işlemleri */
    typedef volatile LONG os_atomic_int_t;
    static inline int os_atomic_load(os_atomic_int_t *v) {
        return (int)InterlockedCompareExchange(v, 0, 0);
    }
    static inline void os_atomic_store(os_atomic_int_t *v, int val) {
        InterlockedExchange(v, (LONG)val);
    }
    static inline int os_atomic_inc(os_atomic_int_t *v) {
        return (int)InterlockedIncrement(v);
    }

#else
    /* POSIX (Linux / macOS) uygulaması */
    #include <pthread.h>
    #include <semaphore.h>
    #include <unistd.h>
    #include <time.h>
    #include <errno.h>

    typedef pthread_t os_thread_t;
    typedef pthread_mutex_t os_mutex_t;
    typedef sem_t os_sem_t;

    static inline int os_mutex_init(os_mutex_t *m) {
        return pthread_mutex_init(m, NULL);
    }

    static inline int os_mutex_destroy(os_mutex_t *m) {
        return pthread_mutex_destroy(m);
    }

    static inline int os_mutex_lock(os_mutex_t *m) {
        return pthread_mutex_lock(m);
    }

    static inline int os_mutex_trylock(os_mutex_t *m) {
        return (pthread_mutex_trylock(m) == 0) ? 0 : 1;
    }

    static inline int os_mutex_unlock(os_mutex_t *m) {
        return pthread_mutex_unlock(m);
    }

    static inline int os_sem_init(os_sem_t *s, unsigned int initial_value, unsigned int max_value) {
        (void)max_value;
        return sem_init(s, 0, initial_value);
    }

    static inline int os_sem_destroy(os_sem_t *s) {
        return sem_destroy(s);
    }

    static inline int os_sem_timedwait(os_sem_t *s, unsigned int timeout_ms) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += timeout_ms / 1000;
        ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }
        int res;
        while ((res = sem_timedwait(s, &ts)) == -1 && errno == EINTR) {
            /* Sinyal kesmesi durumunda yeniden dene */
        }
        return (res == 0) ? 0 : 1;
    }

    static inline int os_sem_post(os_sem_t *s) {
        return sem_post(s);
    }

    static inline int os_thread_create(os_thread_t *thread, void *(*start_routine)(void *), void *arg) {
        return pthread_create(thread, NULL, start_routine, arg);
    }

    static inline int os_thread_join(os_thread_t thread) {
        return pthread_join(thread, NULL);
    }

    static inline void os_sleep_ms(unsigned int ms) {
        struct timespec req;
        req.tv_sec = ms / 1000;
        req.tv_nsec = (long)(ms % 1000) * 1000000L;
        nanosleep(&req, NULL);
    }

    typedef volatile int os_atomic_int_t;
    static inline int os_atomic_load(os_atomic_int_t *v) {
        return __sync_fetch_and_add(v, 0);
    }
    static inline void os_atomic_store(os_atomic_int_t *v, int val) {
        __sync_lock_test_and_set(v, val);
    }
    static inline int os_atomic_inc(os_atomic_int_t *v) {
        return __sync_add_and_fetch(v, 1);
    }

#endif

#endif /* OS_COMPAT_H */
