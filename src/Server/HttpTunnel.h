#pragma once
#include "Server/Url.h"
#include "Server/HttpRequest.h"

namespace tinyhttp {

/**
 * @brief Forwards a request to a destination URL and provides a pointer to the result stream 
 * 
 */
class HttpTunnel {
    public:
        HttpTunnel(const char* url, const char* mime="text/html"){
            HttpLogger.log(Info,"HttpTunnel: %s", url);
            v_url.setUrl(url);
            v_mime = mime;
        }

        /// Executes the get request
        Stream *get() {
            HttpLogger.log(Info,"HttpTunnel::get");
            if (isOk(v_request.get(v_url, v_mime.c_str()))){
                return v_request.client();
            }
            return nullptr;
        }

        HttpRequest& request() {
            return v_request;
        }

        const char *mime() {
            return v_mime.c_str();
        }


    protected:
        Url v_url;
        HttpRequest v_request;
        Str v_mime;

        bool isOk(int code){
            return code>=200 && code<300;
        }

};

}