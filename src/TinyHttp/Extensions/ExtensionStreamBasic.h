#pragma once

#include "TinyHttp/Server/HttpStreamedOutput.h"
#include "TinyHttp/Server/HttpServer.h"
#include "Client.h"

namespace tinyhttp {


/**
 * @brief Extension which supports streaming to multiple clients. It makes sure that same content is streamed 
 * to multiple clients when you call the writes or printlns methods in your loop();
 * Only a subset of the stream output functions is avaiblable!
 */

class ExtensionStreamBasic : public Extension  {
    friend class ExtensionStream;
    friend class ExtensionMusicFileStream;
    public:
        /// Default Constructor
        ExtensionStreamBasic( const char* url,  HttpStreamedOutput &out, TinyMethodID method=T_GET){
            HttpLogger.log(Info,"ExtensionStreamBasic");
            hl.setPath(url);
            hl.method = method;
            this->out = &out;
        }

        ExtensionStreamBasic(const ExtensionStreamBasic&) = delete;
        ExtensionStreamBasic& operator=(const ExtensionStreamBasic&) = delete;

        /// Defines a standard reply header: it is sent to each new client. The string must be valid as long
        /// as the extension is used
        void setReplyHeader(StrView &header){
            hl.header = &header;
        }

        virtual void open(HttpServer *server){
            HttpLogger.log(Info,"ExtensionStreamBasic %s","open");

            auto lambda = [](HttpServer *server_ptr, const char*requestPath, HttpRequestHandlerLine *hl){ 
                HttpReplyHeader reply_header;
                ExtensionStreamBasic *ext = static_cast<ExtensionStreamBasic*>(hl->context[0]);
                HttpStreamedOutput *out = ext->getOutput();
                HttpLogger.log(Debug,"mime: %s",out->mime());

                reply_header.setValues(200, "OK");
                reply_header.put(TRANSFER_ENCODING,CHUNKED);
                reply_header.put(CONTENT_TYPE,out->mime());
                reply_header.put(CONNECTION,CON_CLOSE);
                reply_header.write(server_ptr->client());

                // if a replay header is defined we write it out
                if (hl->header!=nullptr){
                    out->open(server_ptr->connection(), (const uint8_t*)hl->header->c_str(), hl->header->length());
                } else {
                    out->open(server_ptr->connection());
                }
            };
     
            // register new handler
            hl.context[0] = this;
            hl.fn = lambda;
            server->addHandler(&hl);
        }

        // checks if the output is currently open in order to determie if we need to wwrite any data
        HttpStreamedOutput *getOutput(){
             return out;
        }

        // checks if we have any active clients for the id
        bool isOpen(){
            return out->isOpen();
        }

        // closes the ouptut
        void close(){
            out->close();
        }

        // write the content to the ouptut
        int write(uint8_t *content, int len){
            return out->write(content, len);
        }

        // writes a string 
        int print(const char* str){
            return out->print(str);
        }

        // writes a line which terminates with a line break
        int println(const char* str){
            return out->println(str);
        }

    protected:
        HttpStreamedOutput *out = nullptr;
        HttpRequestHandlerLine hl{1};

        void doLoop() override {
            // get the actual client_ptr
            if (out->isOpen()){
                out->doLoop();
            } 
        }   

};

}

