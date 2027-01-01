#pragma once

#include <stdio.h>
#include <string.h>
#include "Client.h"
#include "TinyHttp/Server/HttpLogger.h"
#include "TinyHttp/Server/HttpStreamUtils.h"

namespace tinyhttp {

/**
 * @brief Writes the data chunked to the actual client
 * 
 */
class HttpChunkWriter {
    public:
        /// Writes a chunk which consists of one or two parts. Returns the number of written data
        /// bytes. Empty chunks are ignored because they would end the reply: use writeEnd()
        int writeChunk(Client &client, const char* str, int len, const char* str1=nullptr, int len1=0){
            HttpLogger.log(Debug,"HttpChunkWriter %s","writeChunk");
            if (str1==nullptr) len1 = 0;
            int total = len + len1;
            if (total<=0) return 0;

            // each write might result in a separate network packet: so we combine small chunks
            char buffer[MaxCombined];
            int pos = snprintf(buffer, sizeof(buffer), "%X\r\n", (unsigned) total);
            if (pos + total + 2 <= MaxCombined){
                memcpy(buffer+pos, str, len);
                pos += len;
                if (len1>0) memcpy(buffer+pos, str1, len1);
                pos += len1;
                memcpy(buffer+pos, "\r\n", 2);
                return write(client, buffer, pos+2) ? total : 0;
            }

            if (!write(client, buffer, pos)) return 0;
            int result = writeAll(client, (const uint8_t*)str, len);
            if (result==len && len1>0){
                result += writeAll(client, (const uint8_t*)str1, len1);
            }
            if (result==total) write(client, "\r\n", 2);
            return result;
        }

        int writeChunk(Client &client, const char* str){
            int len = str==nullptr ? 0 : strlen(str);
            return writeChunk(client, str, len);
        }

        /// Ends the chunked reply
        void writeEnd(Client &client){
            write(client, "0\r\n\r\n", 5);
        }

    protected:
        static const int MaxCombined = 256;

        bool write(Client &client, const char* data, size_t len){
            return writeAll(client, (const uint8_t*)data, len) == len;
        }

};

}

