#pragma once

#include <stddef.h>
#include <stdint.h>

namespace tinyhttp {

/**
 * @brief SHA-1 hash: this is only used for the handshake of the WebSockets, where it has no relevance for
 * the security.
 */
class HttpSHA1 {
    public:
        static const int HashLength = 20;

        void update(const uint8_t* data, size_t len) {
            for (size_t j=0;j<len;j++) add(data[j]);
        }

        /// Provides the result: the object can not be used any more afterwards
        void finish(uint8_t (&hash)[HashLength]) {
            uint64_t bits = total * 8;
            add(0x80);
            while (pos!=56) add(0);
            for (int j=7;j>=0;j--) add((uint8_t)(bits >> (j*8)));
            for (int j=0;j<HashLength;j++) hash[j] = (uint8_t)(state[j/4] >> (24-(j%4)*8));
        }

    protected:
        uint32_t state[5] = {0x67452301UL, 0xEFCDAB89UL, 0x98BADCFEUL, 0x10325476UL, 0xC3D2E1F0UL};
        uint8_t block[64];
        int pos = 0;
        uint64_t total = 0;

        static uint32_t rotate(uint32_t value, int bits) {
            return (value << bits) | (value >> (32-bits));
        }

        void add(uint8_t value) {
            block[pos++] = value;
            total++;
            if (pos==64) {
                process();
                pos = 0;
            }
        }

        void process() {
            // we calculate the 80 words in a ring of 16
            uint32_t w[16];
            for (int j=0;j<16;j++) {
                w[j] = (uint32_t)block[j*4]<<24 | (uint32_t)block[j*4+1]<<16 | (uint32_t)block[j*4+2]<<8 | block[j*4+3];
            }
            uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
            for (int j=0;j<80;j++) {
                if (j>=16) w[j&15] = rotate(w[(j+13)&15] ^ w[(j+8)&15] ^ w[(j+2)&15] ^ w[j&15], 1);
                uint32_t f, k;
                if (j<20)      { f = (b & c) | (~b & d);          k = 0x5A827999UL; }
                else if (j<40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1UL; }
                else if (j<60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCUL; }
                else           { f = b ^ c ^ d;                   k = 0xCA62C1D6UL; }
                uint32_t temp = rotate(a, 5) + f + e + k + w[j&15];
                e = d;
                d = c;
                c = rotate(b, 30);
                b = a;
                a = temp;
            }
            state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
        }
};

}
