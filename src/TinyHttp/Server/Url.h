#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Server/HttpLogger.h"

namespace tinyhttp {

/**
 * @brief URL parser which breaks a full url string up into its individual parts
 * 
 * http://pschatzmann.ch:80/path1/path2
 * -> protocol: http
 * -> host: pschatzmann.ch
 * -> port: 80
 * -> url: http://pschatzmann.ch:80/path1/path2
 * -> root: http://pschatzmann.ch:80
 *
 * A fragment (#xyz) is not part of the path and a user:password@ is not part of the host: it is not
 * used for any authentication.
 */
class Url {
    public:
        // empty url
        Url() {
            HttpLogger.log(Info,"Url");
        }
        
        ~Url() {
            HttpLogger.log(Info,"~Url");
            pathStr.clear();
            hostStr.clear();
            protocolStr.clear();
            urlRootStr.clear();
            urlStr.clear();
        }

        // setup url with string
        Url(const char *url){
            setUrl(url);
        }

        // copy constructor
        Url(const Url &url){
            setUrl(const_cast<Url&>(url).url());
        }

        Url& operator=(const Url &url){
            if (this!=&url) setUrl(const_cast<Url&>(url).url());
            return *this;
        }

        const char* url() {return urlStr.c_str();}
        const char* path() { return pathStr.c_str(); }
        const char* host() { return hostStr.c_str();}
        const char* protocol() {return protocolStr.c_str();}
        const char* urlRoot() {return urlRootStr.c_str();} // prefix w/o path -> https://host:port
        int port() {return portInt;}

        void setUrl(const char* url){
            if (url==nullptr) url = "";
            HttpLogger.log(Info,"setUrl %s",url);
            this->urlStr = url;
            this->urlStr.trim();
            parse();
        }

        /// Adds the path in the format which is needed for an url: the result is also valid in xml
        static void addEncoded(Str &result, const char* path) {
            for (const char* p = path; *p!=0; p++) {
                unsigned char c = *p;
                bool is_plain = (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || strchr("/-_.~", c)!=nullptr;
                char text[4];
                snprintf(text, sizeof(text), is_plain ? "%c" : "%%%02X", c);
                result += (const char*)text;
            }
        }

    protected:
        Str pathStr = Str(40);
        Str hostStr = Str(20);
        Str protocolStr = Str(6);
        Str urlRootStr = Str(40);
        Str urlStr = Str(40);
        int portInt = -1;

        void parse() {
            HttpLogger.log(Info,"Url::parse");
            
            portInt = -1; // undefined
            // the fragment (after the #) is only relevant for the browser and never sent to the server
            int end = urlStr.indexOf("#");
            if (end==-1) end = urlStr.length();

            int protocolEnd = urlStr.indexOf("://");
            // a query might contain another url
            int delimiter = findDelimiter(0);
            if (protocolEnd==-1 || delimiter<protocolEnd){
                // relative url: we only have a path
                protocolStr = "";
                hostStr = "";
                urlRootStr = "";
                pathStr.substring(urlStr, 0, end);
                if (pathStr.isEmpty()) pathStr = "/";
                return;
            }
            protocolStr.substring(urlStr, 0, protocolEnd);
            int hostStart = protocolEnd + 3;
            // the host ends with the path, the query or at the end of the string
            int hostEnd = findDelimiter(hostStart);
            urlRootStr.substring(urlStr, 0, hostEnd);
            // ignore an optional user:password@
            for (int j=hostStart; j<hostEnd; j++){
                if (urlStr[j]=='@') hostStart = j+1;
            }
            // an optional port is part of the host: ignore the : in an IPv6 address [::1]
            int portStart = hostStart;
            bool is_ipv6 = urlStr[hostStart]=='[';
            if (is_ipv6){
                while (portStart<hostEnd && urlStr[portStart]!=']') portStart++;
            }
            while (portStart<hostEnd && urlStr[portStart]!=':') portStart++;
            hostStr.substring(urlStr, hostStart, portStart);
            if (is_ipv6){
                hostStr.remove("[");
                hostStr.remove("]");
            }
            if (portStart<hostEnd-1){
                portInt = atoi(urlStr.c_str()+portStart+1);
            } else if (protocolStr.equals("https")){
                portInt = 443;
            } else if (protocolStr.equals("http")){
                portInt = 80;
            } else if (protocolStr.startsWith("ftp")){
                portInt = 21;
            }
            pathStr.substring(urlStr, hostEnd, end);
            if (!pathStr.startsWith("/")){
                pathStr.insert(0, "/");
            }
            HttpLogger.log(Info,"url-> %s",url());
            HttpLogger.log(Info,"path-> %s",path());
           
        }

        // provides the position of the next character that ends the host
        int findDelimiter(int pos){
            while (pos<urlStr.length() && strchr("/?#", urlStr[pos])==nullptr) pos++;
            return pos;
        }

};

}

