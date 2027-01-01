#pragma once

#include <stdint.h>
#include "TinyHttp/Basic/Str.h"

namespace tinyhttp {

/**
 * @brief Base64 encoding: it is used for the login and the handshake of the WebSockets
 */
class HttpBase64 {
    public:
        /// Encodes the data as base64
        static Str encode(const uint8_t* data, int len) {
            static const char* const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            Str result((len+2)/3*4+1);
            for (int j=0;j<len;j+=3) {
                int open = len-j;
                uint32_t value = (uint32_t)data[j]<<16;
                if (open>1) value |= (uint32_t)data[j+1]<<8;
                if (open>2) value |= data[j+2];
                char out[5] = {chars[value>>18 & 63], chars[value>>12 & 63],
                    open>1 ? chars[value>>6 & 63] : '=', open>2 ? chars[value & 63] : '=', 0};
                result += (const char*)out;
            }
            return result;
        }
};

}
