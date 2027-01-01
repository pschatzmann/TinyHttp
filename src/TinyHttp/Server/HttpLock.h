#pragma once

#ifdef ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

namespace tinyhttp {

/**
 * @brief Recursive mutex which protects the data if the server is executed in a separate task: see
 * ExtensionESPTask. On other platforms this does nothing.
 */
class HttpLock {
    public:
        HttpLock() = default;
        HttpLock(const HttpLock&) = delete;
        HttpLock& operator=(const HttpLock&) = delete;

#ifdef ESP32
        ~HttpLock() {
            if (handle!=nullptr) vSemaphoreDelete(handle);
        }
        void lock() {
            if (handle!=nullptr) xSemaphoreTakeRecursive(handle, portMAX_DELAY);
        }
        void unlock() {
            if (handle!=nullptr) xSemaphoreGiveRecursive(handle);
        }

    protected:
        SemaphoreHandle_t handle = xSemaphoreCreateRecursiveMutex();
#else
        void lock() {}
        void unlock() {}
#endif
};

/**
 * @brief Holds the lock until the end of the actual block
 */
class HttpLockGuard {
    public:
        explicit HttpLockGuard(HttpLock &lock) : lock(lock) {
            lock.lock();
        }
        ~HttpLockGuard() {
            lock.unlock();
        }
        HttpLockGuard(const HttpLockGuard&) = delete;
        HttpLockGuard& operator=(const HttpLockGuard&) = delete;

    protected:
        HttpLock &lock;
};

}
