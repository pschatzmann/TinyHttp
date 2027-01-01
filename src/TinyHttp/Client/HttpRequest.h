#pragma once

#include "TinyHttp/Server/HttpHeader.h" 
#include "Client.h"
#include "TinyHttp/Client/HttpChunkReader.h"
#include "TinyHttp/Server/HttpNetwork.h"

namespace tinyhttp {


/**
 * @brief Simple API to process get, put, post, del http requests
 * 
 * The functionality is based on the Arduino Client class.
 *
 * On the platforms with WiFi you can use the default client: otherwise you need to provide one, e.g. an EthernetClient.
 * Please note that the default client does not check the certificate of a https server. If you need this, provide
 * your own client: e.g. a WiFiClientSecure for which you have called setCACert().
 */

class HttpRequest{
    public:
        HttpRequest() {
            HttpLogger.log(Info,"HttpRequest");
#ifdef TINYHTTP_CLIENT
            default_client = HttpConnection::create<TINYHTTP_CLIENT_SECURE>();
            default_client_http = HttpConnection::create<TINYHTTP_CLIENT>();
            setClient(default_client.client());
            is_default_client = true;
#endif
        }

        HttpRequest(Client &client){
            HttpLogger.log(Info,"HttpRequest");
            setClient(client);
        }

        // the chunk reader refers to our reply header
        HttpRequest(const HttpRequest&) = delete;
        HttpRequest& operator=(const HttpRequest&) = delete;

        void setClient(Client &client){
            this->client_ptr = &client;
            this->is_default_client = false;
        }

        // the requests usually need a host. This needs to be set if we did not provide a URL
        void setHost(const char* host){
            HttpLogger.log(Info,"setHost %s", str(host));
            this->host_name = host;
        }

        operator bool() {
            return client_ptr!=nullptr && (bool)*client_ptr;
        }

        virtual bool connected(){
            return client_ptr!=nullptr && client_ptr->connected();
        } 

        virtual int available() {
            if (reply_header.isChunked()){
                return chunk_reader.available();
            }
            return client_ptr==nullptr ? 0 : client_ptr->available();
        }

        virtual void stop(){
            HttpLogger.log(Info,"stop");
            if (client_ptr!=nullptr) client_ptr->stop();
        }

        virtual int post(Url &url, const char* mime, const char *data, int len=-1){
            HttpLogger.log(Info,"post %s", url.url());
            return process(T_POST, url, mime, data, len);
        }

        virtual int put(Url &url, const char* mime, const char *data, int len=-1){
            HttpLogger.log(Info,"put %s", url.url());
            return process(T_PUT, url, mime, data, len);
        }

        virtual int del(Url &url,const char* mime=nullptr, const char *data=nullptr, int len=-1) {
            HttpLogger.log(Info,"del %s", url.url());
            return process(T_DELETE, url, mime, data, len);
        }

        virtual int get(Url &url,const char* acceptMime=nullptr, const char *data=nullptr, int len=-1) {
            HttpLogger.log(Info,"get %s", str(url.url()));
            this->accept = acceptMime==nullptr ? ACCEPT_ALL : acceptMime;
            return process(T_GET, url, nullptr, data, len);
        }

        virtual int head(Url &url,const char* acceptMime=nullptr, const char *data=nullptr, int len=-1) {
            HttpLogger.log(Info,"head %s", url.url());
            this->accept = acceptMime==nullptr ? ACCEPT_ALL : acceptMime;
            return process(T_HEAD, url, nullptr, data, len);
        }

        /// Uploads the indicated number of bytes from the stream: e.g. from a file. Returns 0 if the stream
        /// does not provide enough data
        virtual int put(Url &url, const char* mime, Stream &in, uint32_t size){
            HttpLogger.log(Info,"put %s", url.url());
            if (!sendHeader(T_PUT, url, mime, true, size)) return 0;
            Vector<uint8_t> buffer(0);
            buffer.resize(1024);
            uint32_t open = size;
            while (open>0){
                size_t len = in.readBytes((char*)buffer.data(), open<(uint32_t)buffer.size() ? open : buffer.size());
                if (len==0){
                    HttpLogger.log(Error,"put: the stream has ended too early");
                    setFailed();
                    return 0;
                }
                // the server might refuse the data: then we provide its reply
                if (writeAll(*client_ptr, buffer.data(), len, timeout)!=len) break;
                open -= len;
            }
            return readReply(T_PUT);
        }

        /// Sends a request with any method: e.g. T_PATCH or T_PROPFIND
        virtual int send(TinyMethodID method, Url &url, const char* mime=nullptr, const char *data=nullptr, int len=-1){
            HttpLogger.log(Info,"send %s", url.url());
            return process(method, url, mime, data, len);
        }

        // reads the reply data
        virtual int read(uint8_t* str, int len){            
            if (reply_header.isChunked()){
                return chunk_reader.read(*client_ptr, str, len);
            } else {
                return client_ptr==nullptr ? 0 : client_ptr->read(str, len);
            }
        }

        // read the reply data up to the next new line. For Chunked data we provide 
        // the full chunk!
        virtual int readln(uint8_t* str, int len, bool incl_nl=true){
            if (reply_header.isChunked()){
                return chunk_reader.readln(*client_ptr, str, len, incl_nl);
            } else {
                return chunk_reader.readlnInternal(*client_ptr, str, len, incl_nl);
            }
        }

        /// Reads the data of the reply: waits for the data if necessary and returns 0 at the end
        virtual int readBody(uint8_t* str, int len){
            unsigned long start = millis();
            while (true){
                int result = 0;
                if (reply_header.isChunked()){
                    if (chunk_reader.isEnd()) return 0;
                    result = chunk_reader.read(*client_ptr, str, len);
                    if (result<=0 && !chunk_reader.isEnd() && client_ptr->available()<=0 && !client_ptr->connected()){
                        HttpLogger.log(Warning,"readBody: the connection was closed before the end");
                        return 0;
                    }
                } else {
                    if (body_open==0) return 0;
                    if (client_ptr->available()>0){
                        int max_len = body_open>0 && body_open<len ? body_open : len;
                        result = client_ptr->read(str, max_len);
                    } else if (!client_ptr->connected()){
                        return 0;
                    }
                    if (result>0 && body_open>0) body_open -= result;
                }
                if (result>0) return result;
                if (millis()-start >= timeout){
                    HttpLogger.log(Warning,"readBody: timeout");
                    return 0;
                }
                delay(1);
            }
        }

        /// Returns true if readBody() has provided all the data: false if the connection was lost
        bool isBodyComplete(){
            return reply_header.isChunked() ? chunk_reader.isComplete() : body_open<=0;
        }

        /// Provides the host with the port: the port is only added if it is not the default of the protocol
        static Str hostHeader(Url &url){
            Str result(url.host());
            if (result.indexOf(':')>=0){
                // IPv6 address
                result.insert(0, "[");
                result += "]";
            }
            const char* protocol = str(url.protocol());
            bool is_default = (url.port()==80 && strcmp(protocol,"http")==0)
                || (url.port()==443 && strcmp(protocol,"https")==0) || url.port()<=0;
            if (!is_default){
                result += ":";
                result += url.port();
            }
            return result;
        }

        /// Defines the maximum time in ms to wait for the reply
        virtual void setTimeout(unsigned long timeoutMs){
            timeout = timeoutMs;
            reply_header.setTimeout(timeoutMs);
        }

        // provides the head information of the reply
        virtual HttpReplyHeader &reply(){
            return reply_header;
        }

        /// Provides the header of the next request: e.g. to add an Authorization with put(). The added lines are
        /// only used once
        HttpRequestHeader &header(){
            return request_header;
        }

        virtual void setAgent(const char* agent){
            this->agent = agent;
        }

        virtual void setConnection(const char* connection){
            this->connection = connection;
        }

        virtual void setAcceptsEncoding(const char* enc){
            this->accept_encoding = enc;
        }

        Client *client() {
            return client_ptr;
        }
   
    protected:
        HttpConnection default_client; // for https
        HttpConnection default_client_http;
        bool is_default_client = false;
        bool is_request_sent = false;
        Client *client_ptr = nullptr;
        Str host_header; // host of the url with optional port
        long body_open = -1; // remaining length or -1 if undefined
        unsigned long timeout = HttpIOTimeout;
        Url url;
        HttpRequestHeader request_header;
        HttpReplyHeader reply_header;
        HttpChunkReader chunk_reader{reply_header};
        Str agent;
        Str host_name;
        Str connection{CON_CLOSE};
        const char *accept = ACCEPT_ALL; // only valid for the actual request
        Str accept_encoding;

        static const char* str(const char* in){
            return in==nullptr ? "" : in;
        }

        // the final reply will follow: after 101 the connection is used for another protocol
        static bool isInterim(int status){
            return status>=100 && status<200 && status!=101;
        }

        // opens a connection to the indicated host
        virtual int connect(const char *ip, uint16_t port) {
            HttpLogger.log(Info,"connect %s", str(ip));
            return this->client_ptr->connect(ip, port);
        }

        // ends the request without a reply
        void setFailed(){
            client_ptr->stop();
            reply_header.clear();
            reply_header.setValues(0, "");
            body_open = 0;
        }

        // sends request and reads the reply_header from the server
        virtual int process(TinyMethodID action, Url &url, const char* mime, const char *data, int len=-1){
            if (data!=nullptr && len<0) len = strlen(data);
            if (!sendHeader(action, url, mime, data!=nullptr, len)) return 0;
            if (data!=nullptr && len>0){
                HttpLogger.log(Info,"process - writing data");
                writeAll(*client_ptr, (const uint8_t*)data, len);
            }
            return readReply(action);
        }

        // opens the connection if necessary and sends the request header: returns false if this was not possible
        bool sendHeader(TinyMethodID action, Url &url, const char* mime, bool hasData, uint32_t size){
            // After a request the server closes the connection (unless we use keep-alive); there
            // might also be some unprocessed data or the new url could be on a different server
            if (client_ptr==nullptr){
                HttpLogger.log(Error,"HttpRequest: call setClient() to define the client");
                body_open = 0;
                return false;
            }
            bool is_same_host = strcmp(str(host_header.c_str()), hostHeader(url).c_str())==0;
            if (is_request_sent && (!is_same_host || !connection.equalsIgnoreCase(CON_KEEP_ALIVE))){
                client_ptr->stop();
            }
            is_request_sent = true;
            host_header = hostHeader(url);

            if (!connected()){
                if (is_default_client){
                    bool is_http = StrView(url.protocol()).equals("http");
                    client_ptr = is_http ? &default_client_http.client() : &default_client.client();
                }
                HttpLogger.log(Info,"connecting to host %s port %d", str(url.host()), url.port());
                connect(url.host(), url.port());
                if (!connected()){
                    HttpLogger.log(Error,"could not connect to %s", str(url.host()));
                    setFailed();
                    return false;
                }
            }
            request_header.setValues(action, url.path());
            if (hasData){
                char number[12];
                snprintf(number, sizeof(number), "%lu", (unsigned long)size);
                request_header.put(CONTENT_LENGTH, (const char*)number);
            }
            request_header.put(HOST_C, (host_name.isEmpty() ? host_header : host_name).c_str());    
            if (!agent.isEmpty()) {
                request_header.put(USER_AGENT, agent.c_str());
            }
            if (!accept_encoding.isEmpty()){
                request_header.put(ACCEPT_ENCODING, accept_encoding.c_str());
            }
            if (mime!=nullptr){
                request_header.put(CONTENT_TYPE, mime);
            }

            request_header.put(CONNECTION, connection.isEmpty() ? CON_CLOSE : connection.c_str());
            request_header.put(ACCEPT, accept);
            accept = ACCEPT_ALL;
            
            request_header.write(*client_ptr);
            return true;
        }

        // reads the header of the reply
        int readReply(TinyMethodID action){
            // ignore interim replies: e.g. 100 Continue
            do {
                reply_header.read(*client_ptr);
            } while (isInterim(reply_header.statusCode()));

            const char* content_length = reply_header.get(CONTENT_LENGTH);
            body_open = content_length!=nullptr ? atol(content_length) : -1;
            if (action==T_HEAD || reply_header.statusCode()==204 || reply_header.statusCode()==304){
                // the reply has no data
                body_open = 0;
                chunk_reader.end();
            } else if (reply_header.isChunked()){
                // if we use chunked tranfer we need to read the first chunked length
                chunk_reader.open(*client_ptr);
            }

            return reply_header.statusCode();
        }

};

}
