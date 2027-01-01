#pragma once

#include "TinyHttp/Extensions/ExtensionSDBase.h"
#include "TinyHttp/Server/HttpServer.h"
#include "TinyHttp/Utils/MimeResolver.h"

namespace tinyhttp {

/**
 * @brief Extension which serves the files which are available on the SD card
 * We return the full file content - so use this class only for small files!
 */
class ExtensionSD : public ExtensionSDBase {
    public:    
        ExtensionSD(const char* path="/*", int cspin=-1) : ExtensionSDBase(cspin), path(path) {
            HttpLogger.log(Info,"ExtensionSD %s", path);
        }

        virtual void open(HttpServer *server) {
            HttpLogger.log(Info,"ExtensionSD %s", "open");
            setupSD();

            // define the file handler
            auto lambda = [](HttpServer *server_ptr,const char*requestPath, HttpRequestHandlerLine *hl) { 
                HttpLogger.log(Info,"ExtensionSD::lambda %s", requestPath);
                Str file_name;
                File file;
                if (openFile(requestPath, file_name, file)){
                    MimeResolver resolver;
                    server_ptr->reply(resolver.getMime(file_name.c_str()), file, (int)file.size(), 200);
                    file.close();
                } else {
                    HttpLogger.log(Error, "ExtensionSD - file %s does not exist", requestPath);
                    server_ptr->replyNotFound();
                }
            };
            // register default SD File handler
            server->on(path.c_str(), T_GET, lambda);
        }

    protected:
        Str path;
};

}

