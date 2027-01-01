#pragma once

#include <Arduino.h>

namespace tinyhttp {

/**
 * @brief Random numbers
 */
class HttpRandom {
    public:
        /// Random number: we use the hardware if this is supported
        static uint32_t value() {
#if defined(ESP32)
            return esp_random();
#elif defined(ESP8266)
            return ESP.random();
#else
            // the sequence of random() is always the same if it was not initialized
            uint32_t result = ((uint32_t)random(0x10000L) << 16) | (uint32_t)random(0x10000L);
            return result ^ ((uint32_t)micros() * 2654435761UL);
#endif
        }
};

}
