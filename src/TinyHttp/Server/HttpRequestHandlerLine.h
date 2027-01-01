#pragma once

#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Server/HttpHeader.h"

namespace tinyhttp {


// forward declarations for the callback
class HttpServer;
class HttpRequestHandlerLine;

// Callback function which provides result
typedef void (*web_callback_fn)(HttpServer *server, const char* requestPath, HttpRequestHandlerLine *handlerLine);

/**
 * @brief Used to register and process callbacks 
 * 
 */
class HttpRequestHandlerLine {
    public:
        HttpRequestHandlerLine(int ctxSize=0){
            HttpLogger.log(Info,"HttpRequestHandlerLine");
            if (ctxSize>0){
                own_context.resize(ctxSize);
                context = own_context.data();
                contextCount = ctxSize;
            }
        }

        ~HttpRequestHandlerLine(){
            HttpLogger.log(Info,"~HttpRequestHandlerLine");
            if (release!=nullptr){
                release(this);
            }
        }

        HttpRequestHandlerLine(const HttpRequestHandlerLine&) = delete;
        HttpRequestHandlerLine& operator=(const HttpRequestHandlerLine&) = delete;

        /// Defines the path (which can contain * and ?): we keep a copy
        void setPath(const char* newPath){
            path_str = newPath;
            path = newPath==nullptr ? nullptr : path_str.c_str();
        }

        /// Defines the mime type: we keep a copy
        void setMime(const char* newMime){
            mime_str = newMime;
            mime = newMime==nullptr ? nullptr : mime_str.c_str();
        }

        TinyMethodID method = T_UNDEFINED;
        /// Use setPath() if the string is not valid as long as the handler
        const char* path = nullptr;
        /// Use setMime() if the string is not valid as long as the handler
        const char* mime = nullptr;
        web_callback_fn fn = nullptr;
        /// A context which was provided by the user is not released
        void** context = nullptr;
        int contextCount = 0;
        StrView *header = nullptr;
        /// Optional: releases the objects in the context
        void (*release)(HttpRequestHandlerLine *handlerLine) = nullptr;

    protected:
        Vector<void*> own_context{0};
        Str path_str;
        Str mime_str;
};

}

