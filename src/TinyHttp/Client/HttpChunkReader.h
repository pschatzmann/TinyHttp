#pragma once

#include "TinyHttp/Server/HttpHeader.h"
#include "TinyHttp/Server/HttpLineReader.h"
#include "TinyHttp/Server/HttpLogger.h"

namespace tinyhttp {

/**
 * @brief Http might reply with chunks. So we need to dechunk the data.
 * see https://en.wikipedia.org/wiki/Chunked_transfer_encoding
 */
class HttpChunkReader : public HttpLineReader {
    public:
        /// default constructor
        HttpChunkReader(){
            open_chunk_len = 0;
            has_ended = false;
        }

        /// constructor for processing final header information
        HttpChunkReader(HttpReplyHeader &header){
            http_heaer_ptr = &header;
            open_chunk_len = 0;
            has_ended = false;
        }

        void open(Client &client){
            HttpLogger.log(Debug,"HttpChunkReader %s", "open");
            has_ended = false;
            is_valid = true;
            readChunkLen(client);
        }

        /// Marks the data as completely processed
        void end(){
            open_chunk_len = 0;
            has_ended = true;
            is_valid = true;
        }

        /// Returns true if we have received all the data: false if it was cut off or is invalid
        bool isComplete(){
            return has_ended && is_valid;
        }

        /// Returns true if all chunks have been processed
        bool isEnd(){
            return has_ended;
        }

        // reads a block of data from the chunks: returns 0 if no data is available (yet)
        virtual int read(Client &client, uint8_t* str, int len) {
            HttpLogger.log(Debug,"HttpChunkReader %s", "read");
            if (has_ended && open_chunk_len==0) return 0;

            // read the chunk data - but not more then available
            int read_max = len < open_chunk_len ? len : open_chunk_len;
            int len_processed = client.read(str, read_max);
            if (len_processed<=0) return 0;
            // update current unprocessed chunk
            open_chunk_len -= len_processed;

            // remove traling CR LF from data
            if (open_chunk_len<=0){
                removeCRLF(client);
                readChunkLen(client);
            } 

            return len_processed;
        }

        // reads a single line from the chunks
        virtual int readln(Client &client, uint8_t* str, int len, bool incl_nl=true){
            HttpLogger.log(Debug,"HttpChunkReader %s", "readln");
            if (has_ended && open_chunk_len==0) return 0;

            // we stop at the end of the line, of the chunk or if the string is full
            int len_processed = 0;
            int stored = 0;
            while (open_chunk_len>0 && stored<len-1){
                int c = client.read();
                if (c==-1){
                    if (waitForData(client, FirstCharTimeout)) continue;
                    break;
                }
                open_chunk_len--;
                len_processed++;
                if (c!='\n' || incl_nl) str[stored++] = c;
                if (c=='\n') break;
            }
            if (!incl_nl && stored>0 && str[stored-1]=='\r') stored--;
            str[stored] = 0;

            // the chunks are terminated by a final CRLF
            if (open_chunk_len<=0){
                removeCRLF(client);
                readChunkLen(client);
            }

            return len_processed;

        }

        int available() {
            int result = has_ended ? 0 : open_chunk_len;
            HttpLogger.log(Debug,"HttpChunkReader available=>%d",result);

            return result;
        }


    protected:
        int open_chunk_len;
        bool has_ended=false;
        bool is_valid=true;
        HttpReplyHeader *http_heaer_ptr=nullptr; 


        void removeCRLF(Client &client){
            HttpLogger.log(Debug,"HttpChunkReader %s", "removeCRLF");
            // remove traling CR LF from data: it might be in the next network packet
            waitForData(client, FirstCharTimeout);
            if (client.peek()=='\r'){
                HttpLogger.log(Debug,"HttpChunkReader %s", "removeCR");
                client.read();
                waitForData(client, FirstCharTimeout);
            }
            if (client.peek()=='\n'){
                HttpLogger.log(Debug,"HttpChunkReader %s", "removeLF");
                client.read();
            }
        }


        // we read the chunk length which is indicated as hex value
        virtual void readChunkLen(Client &client) {
            HttpLogger.log(Debug,"HttpChunkReader::readChunkLen");
            uint8_t len_str[51];
            readlnInternal(client, len_str, 50, false);
            HttpLogger.log(Debug,"HttpChunkReader::readChunkLen %s", (const char*)len_str);
            char* end = nullptr;
            open_chunk_len = strtol((char*)len_str, &end, 16);
            if (end==(char*)len_str || open_chunk_len<0){
                HttpLogger.log(Error,"HttpChunkReader: invalid chunk length '%s'", (const char*)len_str);
                is_valid = false;
            }

            HttpLogger.log(Debug,"HttpChunkReader::readChunkLen->%d", open_chunk_len);

            if (open_chunk_len<=0){
                open_chunk_len = 0;
                has_ended = true;
                HttpLogger.log(Debug,"HttpChunkReader::readChunkLen %s", "last chunk received");
                // processing of additinal final headers after the chunk end
                if (http_heaer_ptr!=nullptr){
                     http_heaer_ptr->readExt(client);
                } else {
                    while (readlnInternal(client, len_str, 50, false)>0 && len_str[0]!=0);
                }
            }
        }
};   

}
