#pragma once

#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Server/HttpChunkWriter.h"
#include "TinyHttp/Server/HttpNetwork.h"

namespace tinyhttp {

/**
 * @brief Processing of a single stream to a single client. 
 * In the loop we can simply provide individual small chunks
 * until we are done.
 * 
 * We work on a copy of the connection: see HttpServer::connection(). The input stream must be valid until
 * the processing is finished.
 */

class HttpStreamCopy {
    public:
        HttpStreamCopy(Stream &input, const HttpConnection &client, int outputSize=215) : client(client) {
            this->is_open=true;
            this->input_ptr = &input;
            this->buffer.resize(outputSize);
        }

        HttpStreamCopy(const HttpStreamCopy&) = delete;
        HttpStreamCopy& operator=(const HttpStreamCopy&) = delete;

        ~HttpStreamCopy(){
            close();
        }

        bool isOpen(){
            return is_open;
        }

        void doLoop(){
            if (is_open) {
                int len = 0;
                if(input_ptr->available()>0 && client.connected()){
                    len = input_ptr->readBytes(buffer.data(), buffer.size());
                }
                if (len<=0 || writer.writeChunk(client, buffer.data(), len)!=len){
                    close();
                }
            }
        }

    protected:
        HttpChunkWriter writer;
        Stream *input_ptr;
        HttpConnection client;
        Vector<char> buffer{0};
        bool is_open;


        void close() {
            if (is_open){
                is_open = false;
                if (client.connected()) writer.writeEnd(client);
                client.stop();
            }            
        }

};

}
