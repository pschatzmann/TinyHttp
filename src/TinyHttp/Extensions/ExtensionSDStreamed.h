#pragma once

#include "TinyHttp/Extensions/ExtensionSDBase.h"
#include "TinyHttp/Server/HttpServer.h"
#include "TinyHttp/Server/HttpStreamCopy.h"
#include "TinyHttp/Utils/MimeResolver.h"

namespace tinyhttp {

/**
 * @brief Extension which serves the files which are available on the SD card
 * The content is returned in chunks via the processing loop
 */
class ExtensionSDStreamed : public ExtensionSDBase {
    public:    
        ExtensionSDStreamed(const char* path="/*", int cspin=-1) : ExtensionSDBase(cspin), path(path) {
            HttpLogger.log(Info,"ExtensionSDStreamed %s", path);
        }

        ExtensionSDStreamed(const ExtensionSDStreamed&) = delete;
        ExtensionSDStreamed& operator=(const ExtensionSDStreamed&) = delete;

        ~ExtensionSDStreamed() {
            for (auto i = output.begin(); i != output.end(); ++i) {
                delete *i;
            }
        }

        virtual void open(HttpServer *server) {
            setupSD();
            // define the file handler
            auto lambda = [](HttpServer *server_ptr, const char*requestPath, HttpRequestHandlerLine *hl) { 
                static_cast<ExtensionSDStreamed*>(hl->context[0])->getData(server_ptr, requestPath, hl);
            };

            // register default SD File handler
            context[0] = this;
            server->on(path.c_str(), T_GET, lambda, context, 1);
        }

        // remove closed output from further processing
        void cleanup() {
            for (int j = (int)output.size()-1; j>=0; j--) {
                OpenFile *out = output[j];
                if (!out->copy->isOpen()){ 
                    output.erase(output.begin()+j);
                    delete out;
                }
            }        
        }

    protected:
        /**
         * @brief File which is sent to a client: it must be available as long as we copy the data
         */
        struct OpenFile {
            File file;
            HttpStreamCopy *copy = nullptr;
            ~OpenFile() {
                delete copy;
                file.close();
            }
        };
        List<OpenFile*> output;
        Str path;
        void* context[1] = {nullptr};

        // process chunk for each open request
        virtual void doLoop() override {
            for (auto i = output.begin(); i != output.end(); ++i) {
                HttpStreamCopy *copy = (*i)->copy;
                if (copy->isOpen()){ 
                    copy->doLoop();
                }
            }  
            cleanup();      
        }

        // Callback logic implementation
        void getData(HttpServer *server_ptr, const char*requestPath, HttpRequestHandlerLine *hl) { 
            // rewrites are already considered in the request path
            HttpLogger.log(Info,"getData %s", requestPath);
            OpenFile *out = new OpenFile();
            Str file_name;
            if (openFile(requestPath, file_name, out->file)){
                // provide reply header
                MimeResolver resolver;
                server_ptr->replyChunked(resolver.getMime(file_name.c_str()), 200);

                // setup incremental reply chunks
                out->copy = new HttpStreamCopy(out->file, server_ptr->connection());
                output.push_back(out);
            } else {
                delete out;
                HttpLogger.log(Error, "ExtensionSDStreamed - file %s does not exist", requestPath);
                server_ptr->replyNotFound();
            }
        }

};

}

