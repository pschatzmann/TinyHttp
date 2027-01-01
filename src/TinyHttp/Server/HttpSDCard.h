#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>

namespace tinyhttp {

/**
 * @brief Starts the SD card: some SD libraries (e.g. for the ESP8266 and the Raspberry Pico) do not provide
 * a default for the CS pin
 */
class HttpSDCard {
    public:
        /// Starts the SD card with the indicated CS pin: with -1 we use the standard pin
        static bool begin(int cspin=-1) {
            return cspin==-1 ? beginDefault(SD, 0) : (bool) SD.begin(cspin);
        }

    protected:
        template <class T>
        static auto beginDefault(T &sd, int) -> decltype((bool) sd.begin()) {
            return (bool) sd.begin();
        }
        template <class T>
        static bool beginDefault(T &sd, long) {
            return (bool) sd.begin(SS);
        }
};

}
