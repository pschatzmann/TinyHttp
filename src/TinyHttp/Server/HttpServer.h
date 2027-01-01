#pragma once

#include <stdlib.h> 
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Vector.h"
#include "Server.h"
#include "Client.h"
#include "TinyHttp/Server/HttpHeader.h"
#include "TinyHttp/Server/HttpRequestHandlerLine.h"
#include "TinyHttp/Server/HttpRequestRewrite.h"
#include "TinyHttp/Extensions/Extension.h"
#include "TinyHttp/Server/HttpChunkWriter.h"
#include "TinyHttp/Server/HttpBufferedStream.h"
#include "TinyHttp/Server/HttpTunnel.h"
#include "TinyHttp/Server/HttpLock.h"
#include "TinyHttp/Server/HttpBase64.h"
#include "TinyHttp/Server/HttpNetwork.h"


namespace tinyhttp {

/**
 * @brief A Simple Header only implementation of Http Server that allows the registration of callback
 * functions. This is based on the Arduino Server class.
 *
 * You can use the server object of any network library: e.g. a WiFiServer or an EthernetServer. If its begin()
 * method does not support a port, you need to define it in the constructor of the server object.
 */
class HttpServer {
    public:
        /// The server object must be valid as long as the HttpServer is used
        template <class ServerT>
        HttpServer(ServerT &server, int bufferSize=1024){
            HttpLogger.log(Info,"HttpServer");
            this->server_ptr = new HttpNetworkServerT<ServerT>(server);
            this->buffer_size = bufferSize;
            this->buffer.resize(bufferSize);
        }

        ~HttpServer(){
            HttpLogger.log(Info,"~HttpServer");
            for (auto it = extension_collection.begin(); it != extension_collection.end(); ++it){
                forgetServer(**it);
            }
            for (auto it = handler_collection.begin(); it != handler_collection.end(); ++it){
                if ((*it).is_owned) delete (*it).line;
            }
            delete server_ptr;
        }

        HttpServer(HttpServer&) = delete;
        HttpServer(const HttpServer&) = delete;
        HttpServer& operator=(const HttpServer&) = delete;

#ifdef TINYHTTP_WIFI
        /// Starts the server on the indicated port - calls WiFi.begin(ssid, password);
        bool begin(int port, const char* ssid, const char* password){
            this->port = port;
            login(ssid, password);
            return begin(port);
        }
#endif

        /// Starts the server on the indicated port
        bool begin(int port){
            HttpLogger.log(Info,"HttpServer %s:%d","begin", port);
            HttpLockGuard guard(lock);
            this->port = port;
            this->is_active = true;
            server_ptr->begin(port);
            buffer.resize(buffer_size);
            return true;
        }

#ifdef TINYHTTP_WIFI
        /// Starts the Wifi connection
        void login(const char* ssid, const char* password){
            if (WiFi.status() != WL_CONNECTED && ssid!=nullptr && password!=nullptr){
                WiFi.begin(ssid, password);
                while (WiFi.status() != WL_CONNECTED) {        
                    delay(500);
                    Serial.print(".");
                }
#ifdef ESP32
                WiFi.setSleep(false);
#endif
                Serial.println();
                Serial.print("Started Server at ");
                Serial.print(WiFi.localIP());
                Serial.print(":");
                Serial.println(port);
            }
        }

#endif

        /// Defines the local ip address: this is needed if you do not use WiFi, e.g. setLocalIP(Ethernet.localIP())
        void setLocalIP(IPAddress address) {
            local_ip = address;
            is_local_ip_defined = true;
        }

        /// Provides the local ip address: by default this is the address of the WiFi
        IPAddress &localIP() {
#ifdef TINYHTTP_WIFI
            if (!is_local_ip_defined) local_ip = WiFi.localIP();
#endif
            return local_ip;
        }

        /// stops the server_ptr
        void end(){
            HttpLogger.log(Info,"HttpServer %s","end");
            HttpLockGuard guard(lock);
            is_active = false;
            while (!pending_clients.empty()){
                pending_clients.front().client.stop();
                pending_clients.pop_front();
            }
            server_ptr->end();
            buffer.clear();
            buffer.shrink_to_fit();
        }

        /// adds a rewrite rule
        void rewrite(const char* from, const char* to){
            HttpLockGuard guard(lock);
            rewrite_collection.push_back(HttpRequestRewrite(from, to));
        }


        /// register a generic handler: the context must be valid as long as the handler is used
        void on(const char* url, TinyMethodID method, web_callback_fn fn,void* ctx[]=nullptr, int ctxCount=0){
            HttpLogger.log(Info,"on-generic %s",url);
            HttpRequestHandlerLine *hl = new HttpRequestHandlerLine();
            hl->setPath(url);
            hl->fn = fn;
            hl->method = method;
            hl->context = ctx;
            hl->contextCount = ctxCount;
            addOwnHandler(hl);
        }

        /// register a handler with mime
        void on(const char* url, TinyMethodID method, const char* mime, web_callback_fn fn){
            HttpLogger.log(Info,"on-mime %s",url);
            HttpRequestHandlerLine *hl = new HttpRequestHandlerLine();
            hl->setPath(url);
            hl->fn = fn;
            hl->method = method;
            hl->setMime(mime);
            addOwnHandler(hl);
        }


        /// register a handler which provides the indicated string. The string is not copied, because it might
        /// be big: so it must be valid as long as the server is used
        void on(const char* url, TinyMethodID method, const char* mime, const char* result) {
            HttpLogger.log(Info,"on-strings");

            auto lambda = [](HttpServer *server_ptr,const char*requestPath, HttpRequestHandlerLine *hl) { 
                HttpLogger.log(Info,"on-strings %s","lambda");
                if (hl->contextCount<2){
                    HttpLogger.log(Error,"The context is not available");
                    return;
                }
                const char* mime = static_cast<Str*>(hl->context[0])->c_str();
                const char* msg = static_cast<StrView*>(hl->context[1])->c_str();
                server_ptr->reply(mime, msg, 200);
            };
            HttpRequestHandlerLine *hl = new HttpRequestHandlerLine(2);
            hl->context[0] = new Str(mime);
            hl->context[1] = new StrView(result);
            hl->release = [](HttpRequestHandlerLine *hl) {
                delete static_cast<Str*>(hl->context[0]);
                delete static_cast<StrView*>(hl->context[1]);
            };
            hl->setPath(url);
            hl->fn = lambda;
            hl->method = method;
            addOwnHandler(hl);
        }
  
        /// register a redirection
        void on(const char*url, TinyMethodID method, Url &redirect){
            HttpLogger.log(Info,"on-redirect");
            auto lambda = [](HttpServer *server_ptr, const char*requestPath, HttpRequestHandlerLine *hl) { 
                if (hl->contextCount<1){
                    HttpLogger.log(Error,"The context is not available");
                    return;
                }
                HttpLogger.log(Info,"on-redirect %s","lambda");
                HttpReplyHeader reply_header;
                Url *url = static_cast<Url*>(hl->context[0]);
                reply_header.setValues(301, "Moved");
                reply_header.put(LOCATION, url->url());
                reply_header.put("X-Forwarded-Host",server_ptr->localHost());
                reply_header.put(CONTENT_LENGTH, 0);
                reply_header.put(CONNECTION, CON_CLOSE);
                reply_header.write(server_ptr->client());
                server_ptr->endClient(); 
            };

            HttpRequestHandlerLine *hl = new HttpRequestHandlerLine(1);
            hl->context[0] = new Url(redirect);
            hl->release = [](HttpRequestHandlerLine *hl) {
                delete static_cast<Url*>(hl->context[0]);
            };
            hl->setPath(url);
            hl->fn = lambda;
            hl->method = method;
            addOwnHandler(hl);
        }

        /// register a tunnel: the reply is provided by the indicated url
        void on(const char*url, TinyMethodID method, HttpTunnel &tunnel){
            HttpLogger.log(Info,"on-HttpTunnel %s",url);

            auto lambda = [](HttpServer *server_ptr,const char*requestPath, HttpRequestHandlerLine *hl) { 
                HttpLogger.log(Info,"on-HttpTunnel %s","lambda");
                HttpTunnel *p_tunnel = static_cast<HttpTunnel*>(hl->context[0]);
                if (p_tunnel==nullptr){
                    HttpLogger.log(Error,"p_tunnel is null");
                    server_ptr->replyNotFound();
                    return;
                }
                const char* mime = hl->mime;
                // execute T_GET request 
                Stream *p_in = p_tunnel->get();
                if (p_in==nullptr){
                    HttpLogger.log(Error,"p_in is null");
                    server_ptr->replyNotFound();
                    return;
                }
                // provide result
                server_ptr->reply(mime, p_tunnel->request());
            };

            HttpRequestHandlerLine *hl = new HttpRequestHandlerLine(1);
            hl->setPath(url);
            hl->method = method;
            hl->setMime(tunnel.mime());
            hl->context[0] = &tunnel;
            hl->fn = lambda;
            addOwnHandler(hl);
        }

        /// generic handler - you can overwrite this method to provide your specifc processing logic
        bool onRequest(const char* path) {
            HttpLogger.log(Info,"onRequest %s", path);

            bool result = false;
            // check in registered handlers
            Str pathStr{path};
            // if path contains a query string (or a fragment), remove it
            pathStr.setLength(strcspn(path, "?#"));
            HttpLogger.log(Debug, "onRequest - pathStr: %s", pathStr.c_str());

            for (auto it = handler_collection.begin() ; it != handler_collection.end(); ++it) {
                HttpRequestHandlerLine *handler_line_ptr = (*it).line;
                HttpLogger.log(Info,"onRequest - checking: %s %s %s", nullstr(handler_line_ptr->path), methods[handler_line_ptr->method], nullstr(handler_line_ptr->mime));

                if (handler_line_ptr->fn!=nullptr
                && pathStr.matches(handler_line_ptr->path) 
                && (request_header.method() == handler_line_ptr->method || handler_line_ptr->method == T_ANY)
                && matchesMime(handler_line_ptr->mime, request_header.accept())) {
                    // call registed handler function
                    HttpLogger.log(Info,"onRequest %s","->found");
                    handler_line_ptr->fn(this, path, handler_line_ptr);
                    result = true;
                    break;
                }
            }
            return result;
        }

        /// chunked reply with data from an input stream
        void replyChunked(const char* contentType, Stream &inputStream, int status=200, const char* msg=SUCCESS) {
            replyChunked(contentType, status, msg);
            HttpChunkWriter chunk_writer;
            while (inputStream.available()){
                int len = inputStream.readBytes(buffer.data(), buffer_size);
                // stop at the end of the data or if the client is gone
                if (len<=0 || chunk_writer.writeChunk(client(),(const char*)buffer.data(), len)!=len) break;
            }
            // final chunk
            chunk_writer.writeEnd(client());
            endClient();
        }

        /// start of chunked reply: use HttpChunkWriter to provde the data 
        void replyChunked(const char* contentType, int status=200, const char* msg=SUCCESS) {
            HttpLogger.log(Info,"reply %s","replyChunked");
            reply_header.setValues(status, msg);
            reply_header.put(TRANSFER_ENCODING,CHUNKED);
            reply_header.put(CONTENT_TYPE,contentType);
            reply_header.put(CONNECTION,CON_CLOSE);
            reply_header.write(this->client());
        }

        /// write reply - copies the indicated number of bytes from the input stream. If the size is negative we send
        /// all available data without Content-Length
        void reply(const char* contentType, Stream &inputStream, int size, int status=200, const char* msg=SUCCESS){
            HttpLogger.log(Info,"reply %s","stream");
            reply_header.setValues(status, msg);
            if (size>=0) reply_header.put(CONTENT_LENGTH,size);
            reply_header.put(CONTENT_TYPE,contentType);
            reply_header.put(CONNECTION,CON_CLOSE);
            reply_header.write(this->client());

            int open = size;
            while (open!=0){
                if (inputStream.available()<=0){
                    // the promised data might arrive later
                    if (size<0 || !waitForData(inputStream, timeout)) break;
                }
                int max_len = open>0 && open<buffer_size ? open : buffer_size;
                int len = inputStream.readBytes(buffer.data(), max_len);
                // stop at the end of the data or if the client is gone
                if (len<=0 || !write(buffer.data(), len)) break;
                if (open>0) open -= len;
            }
            if (open>0) HttpLogger.log(Error,"reply: %d bytes are missing", open);
            endClient();
        }

        /// write reply - forwards the data of a http request
        void reply(const char* contentType, HttpRequest &request, int status=200, const char* msg=SUCCESS){
            HttpLogger.log(Info,"reply %s","request");
            reply_header.setValues(status, msg);
            // the length is not known if the data is chunked
            if (!request.reply().isChunked()){
                reply_header.put(CONTENT_LENGTH, request.reply().get(CONTENT_LENGTH));
            }
            reply_header.put(CONTENT_TYPE,contentType);
            reply_header.put(CONNECTION,CON_CLOSE);
            reply_header.write(this->client());
            int len;
            while ((len = request.readBody((uint8_t*)buffer.data(), buffer_size))>0){
                if (!write(buffer.data(), len)) break;
            }
            request.stop();
            endClient();
        }

        /// write reply - using callback that writes to stream
        void reply(const char* contentType, void(*callback)(Stream&out), int status=200, const char* msg=SUCCESS){
            HttpLogger.log(Info,"reply %s","callback");
            reply_header.setValues(status, msg);
            reply_header.put(CONTENT_TYPE,contentType);
            reply_header.put(CONNECTION,CON_CLOSE);
            reply_header.write(this->client());
            HttpBufferedStream out(client(), buffer.data(), buffer_size);
            callback(out);
            out.flush();
            //inputStream.close();
            endClient();
        }

        /// write reply - string with header size
        void reply(const char* contentType, const char* str, int status=200, const char* msg=SUCCESS){
            HttpLogger.log(Info,"reply %s","str");
            if (str==nullptr) str = "";
            int len = strlen(str);
            reply_header.setValues(status, msg);
            reply_header.put(CONTENT_LENGTH,len);
            reply_header.put(CONTENT_TYPE,contentType);
            reply_header.put(CONNECTION,CON_CLOSE);
            reply_header.write(this->client());
            write(str, len);
            endClient();
        }

        /// write OK reply with 200 SUCCESS
        void replyOK() {
            reply(200, SUCCESS );
        }

        /// write 404 reply 
        void replyNotFound() {
            HttpLogger.log(Info,"reply %s","404");
            reply(404,"Page Not Found" );
        }

        /// Checks the user and password (Basic authentication). Without https they can be read by others in the same
        /// network
        bool isLoginValid(const char* user, const char* password) {
            const char* header = request_header.get("Authorization");
            if (header==nullptr || strncasecmp(header, "Basic ", 6)!=0) return false;
            header += 6;
            while (*header==' ') header++;
            Str login(user);
            login += ":";
            login += password;
            Str expected = HttpBase64::encode((const uint8_t*)login.c_str(), login.length());
            // the time must not depend on the number of correct characters
            size_t len = strlen(header);
            uint8_t diff = len==(size_t)expected.length() ? 0 : 1;
            for (size_t j=0; j<len && j<(size_t)expected.length(); j++) diff |= header[j] ^ expected.c_str()[j];
            return diff==0;
        }

        /// Same as above, but we ask for the login with a 401 reply if it is not valid: call this at the beginning of
        /// your handler and just return if the result is false
        bool requireLogin(const char* user, const char* password, const char* realm="TinyHttp") {
            if (isLoginValid(user, password)) return true;
            putLoginRequest(reply_header, realm);
            reply(401, "Unauthorized");
            return false;
        }

        /// Adds the request for a login to the header of a 401 reply
        static void putLoginRequest(HttpReplyHeader &header, const char* realm) {
            Str value("Basic realm=\"");
            value += realm;
            value += "\", charset=\"UTF-8\"";
            header.put("WWW-Authenticate", value.c_str());
        }

        /// Writes the status and message to the reply
        void reply(int status, const char* msg) {
            HttpLogger.log(Info,"reply %d",status);
            reply_header.setValues(status, msg);
            reply_header.put(CONTENT_LENGTH, 0);
            reply_header.put(CONNECTION, CON_CLOSE);
            reply_header.write(this->client());
            endClient();
        }

        /// provides the request header
        HttpRequestHeader &requestHeader() {
            return request_header;
        }     

        /// provides the length of the data in the request or 0 if it is not defined
        long contentLength() {
            const char* len = request_header.get(CONTENT_LENGTH);
            return len==nullptr ? 0 : atol(len);
        }

        /// provides the reply header
        HttpReplyHeader & replyHeader() {
            return reply_header;
        }   

        /// closes the connection to the current client_ptr
        void endClient() {
            HttpLogger.log(Info,"HttpServer %s","endClient");
            //client().flush();
            if (connection_ptr!=nullptr) connection_ptr->stop();
        }

        /// print a CR LF
        void crlf() {
            client().print("\r\n");
            //client().flush();
        }

        /// registers an extension: its handlers are removed when the extension is destroyed
        void addExtension(Extension &out){
            HttpLogger.log(Info,"HttpServer %s","addExtension");
            HttpLockGuard guard(lock);
            for (auto it = extension_collection.begin(); it != extension_collection.end(); ++it){
                if (*it==&out){
                    HttpLogger.log(Warning,"addExtension: the extension was already added");
                    return;
                }
            }
            extension_collection.push_back(&out);
            Extension::Registration registration;
            registration.server = this;
            registration.remove = [](HttpServer *server, Extension *extension){ server->removeExtension(*extension); };
            out.registrations.push_back(registration);

            // the handlers which are added by open() belong to the extension
            Extension *prior = open_extension;
            open_extension = &out;
            out.open(this);
            open_extension = prior;
        }

        /// removes an extension together with its handlers
        void removeExtension(Extension &ext){
            HttpLogger.log(Info,"HttpServer %s","removeExtension");
            // the extension might just be in destruction: so its handlers might not exist any more
            HttpLockGuard guard(lock);
            for (int pos=(int)handler_collection.size()-1; pos>=0; pos--){
                Handler handler = handler_collection[pos];
                if (handler.extension==&ext){
                    handler_collection.erase(handler_collection.begin()+pos);
                    if (handler.is_owned) delete handler.line;
                }
            }
            for (int pos=(int)extension_collection.size()-1; pos>=0; pos--){
                if (extension_collection[pos]==&ext) extension_collection.erase(extension_collection.begin()+pos);
            }
            forgetServer(ext);
        }

        /// adds a new handler
        /// (which must be valid as long as the server or the related extension is used)
        void addHandler(HttpRequestHandlerLine *handlerLinePtr){
            addHandler(handlerLinePtr, false);
        }

        /// Legacy method: same as copy();
        void doLoop(){
            copy();
        }

        /// Call this method from your loop!
        void copy(){
            if (!is_active) return;
            int delay_ms = 0;
            {
                HttpLockGuard guard(lock);
                // it might have been stopped by another task
                if (!is_active) return;
                acceptClient();
                HttpConnection client;
                if (nextClient(client)) {
                    HttpLogger.log(Info,"copy: hasClient");
                    connection_ptr = &client;
                    // process the new client with standard functionality
                    processRequest();
                    // process doLoop of all registed (and opened) extension_collection 
                    processExtensions();
                    connection_ptr = nullptr;
                } else {
                    // the open streams need to be processed also if there is no new client
                    processExtensions();
                    delay_ms = pending_clients.empty() ? no_connect_dela : 1;
                }
            }
            // give other tasks a chance 
            if (delay_ms>0) delay(delay_ms);
        }

        /// Provides the current client
        Client &client() {
            return connection_ptr->client();
        }

        /// Provides the current connection: a copy can be used to send data after the callback has ended
        HttpConnection &connection() {
            return *connection_ptr;
        }

        /// Provides true if the server has been started
        operator bool(){
            return is_active;
        }

        /// Determines the local ip address 
        const char *localHost() {
            // not cached: it is only valid after we are connected and it might change
            IPAddress &ip = localIP();
            char address[16];
            snprintf(address, sizeof(address), "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
            local_host = address;
            return local_host.c_str();
        }

        void setNoConnectDelay(int delay){
            no_connect_dela = delay;
        }

        /// Defines the client timeout in milliseconds
        void setTimeout(int timeout){
            this->timeout = timeout;
        }   

        /// Defines the maximum number of connected clients which have not sent their request yet: the default is 5.
        /// Use a lower value if your network hardware supports only a few connections: e.g. 4 for the W5100
        void setMaxPendingClients(int count){
            max_pending_clients = count<1 ? 1 : count;
        }

        /// Defines how long (in milliseconds) we wait for the request of a connected client
        void setRequestTimeout(unsigned long timeout){
            request_timeout = timeout;
        }

        /// Defines the maximum length of a header line (incl. the url). The default is MaxHeaderLineLength
        void setMaxHeaderLineLength(int len){
            request_header.setMaxLineLength(len);
        }

    protected:
        /**
         * @brief Registered handler with the information who needs to release it
         */
        struct Handler {
            HttpRequestHandlerLine *line = nullptr;
            bool is_owned = false;          // deleted by the server
            Extension *extension = nullptr; // extension which has added the handler
        };
        /**
         * @brief Connected client which has not sent any data yet
         */
        struct PendingClient {
            HttpConnection client;
            unsigned long start = 0;
        };

        // data
        HttpRequestHeader request_header;
        HttpReplyHeader reply_header;
        List<Handler> handler_collection;
        List<Extension*> extension_collection;
        List<HttpRequestRewrite> rewrite_collection;
        List<PendingClient> pending_clients;
        Extension *open_extension = nullptr;
        HttpLock lock;
        HttpConnection *connection_ptr = nullptr;
        HttpNetworkServer *server_ptr = nullptr;
        IPAddress local_ip;
        bool is_local_ip_defined = false;
        int max_pending_clients = 5;
        bool is_active = false;
        Vector<char> buffer{0};
        Str local_host;
        int buffer_size = 0;
        int no_connect_dela = 20;
        int port = 80;
        int timeout = 1000;
        unsigned long request_timeout = HttpIOTimeout;

        /// adds a handler which will be deleted by the server
        void addOwnHandler(HttpRequestHandlerLine *handlerLinePtr){
            addHandler(handlerLinePtr, true);
        }

        void addHandler(HttpRequestHandlerLine *handlerLinePtr, bool isOwned){
            HttpLockGuard guard(lock);
            Handler handler;
            handler.line = handlerLinePtr;
            handler.is_owned = isOwned;
            handler.extension = open_extension;
            handler_collection.push_back(handler);
        }

        /// The extension does not need to inform us any more when it is destroyed
        void forgetServer(Extension &ext){
            for (int pos=(int)ext.registrations.size()-1; pos>=0; pos--){
                if (ext.registrations[pos].server==this) ext.registrations.erase(ext.registrations.begin()+pos);
            }
        }

        /// The request might arrive later than the connection: so we just remember the client
        void acceptClient(){
            HttpConnection client = server_ptr->accept();
            if (!client.isDefined()) return;
            client.setNoDelay();
            // available() is blocking on some platforms: a client w/o request must not delay the others
            client.setTimeout(1);
            if (pending_clients.size()>=(size_t)max_pending_clients){
                HttpLogger.log(Warning,"too many clients without request");
                pending_clients.front().client.stop();
                pending_clients.pop_front();
            }
            PendingClient pending;
            pending.client = client;
            pending.start = millis();
            pending_clients.push_back(pending);
        }

        /// Provides the first client which has sent some data
        bool nextClient(HttpConnection &result){
            for (int pos=0; pos<(int)pending_clients.size();){
                PendingClient &pending = pending_clients[pos];
                bool has_data = pending.client.available()>0;
                if (has_data){
                    result = pending.client;
                    result.setTimeout(timeout);
                } else if (pending.client.connected() && millis()-pending.start<request_timeout){
                    pos++;
                    continue;
                } else {
                    HttpLogger.log(Info,"client without request");
                    pending.client.stop();
                }
                pending_clients.erase(pending_clients.begin()+pos);
                if (has_data) return true;
            }
            return false;
        }

        /// Writes the data to the actual client: returns false if this was not possible
        bool write(const char* data, size_t len){
            return writeAll(client(), (const uint8_t*)data, len) == len;
        }

        /// Converts null to an empty string
        const char* nullstr(const char* in){
            return in==nullptr ? "":in;
        }


        // process a full request and send the reply
        void processRequest(){
            HttpLogger.log(Info,"processRequest");
            request_header.read(this->client());
            // provide reply with empty header
            reply_header.clear();
            if (request_header.isFirstLineCutOff()){
                reply(414, "URI Too Long");
                return;
            }
            // determine the path
            const char* path = request_header.urlPath();
            path = resolveRewrite(path);
            bool processed = onRequest(path);
            if (!processed){
                replyNotFound();
            }                   
        }

        /// executes the doLoop of all extension_collection
        void processExtensions(){
            //if (extension_collection.size()>0) HttpLogger.log(Info,"processExtensions");
            // we handle all open clients
            for (auto i = extension_collection.begin(); i != extension_collection.end(); ++i) {
                Extension *ext = (*i);
                // register new client
                ext->doLoop();
            }    
        }

        /// determiens the potentially rewritten url which should be used for the further processing
        const char *resolveRewrite(const char* from){
             for (auto i = rewrite_collection.begin(); i != rewrite_collection.end(); ++i) {
                HttpRequestRewrite &rewrite = (*i);
                if (rewrite.from.matches(from)){
                    return rewrite.to.c_str();
                }
            }    
            return from;
        }

        /// compares mime of handler with the accepted mimes of the request (e.g. text/html, text/*;q=0.8): provides
        /// true if one matches or if one is not defined (=any value). Parameters like the charset are ignored
        bool matchesMime(const char *handler_mime, const char* request_mime) {
            if (handler_mime==nullptr || request_mime==nullptr || *request_mime==0){
                return true;
            }
            int handler_len = mimeLength(handler_mime);
            while (*request_mime!=0){
                while (*request_mime==' ' || *request_mime=='\t' || *request_mime==',') request_mime++;
                int len = mimeLength(request_mime);
                if (len>0 && isSameMime(handler_mime, handler_len, request_mime, len)) return true;
                // move to next entry
                request_mime += strcspn(request_mime, ",");
            }
            return false;
        }

        /// length of a mime type without parameters
        static int mimeLength(const char* mime){
            return strcspn(mime, ";, \t");
        }

        /// compares the type and subtype: each of them can be a * on both sides
        static bool isSameMime(const char* a, int lenA, const char* b, int lenB){
            int typeA = strcspn(a, "/;, \t");
            int typeB = strcspn(b, "/;, \t");
            if (!isSameMimePart(a, typeA, b, typeB)) return false;
            // there is no subtype
            if (typeA>=lenA || typeB>=lenB) return *a=='*' || *b=='*' || (typeA>=lenA && typeB>=lenB);
            return isSameMimePart(a+typeA+1, lenA-typeA-1, b+typeB+1, lenB-typeB-1);
        }

        static bool isSameMimePart(const char* a, int lenA, const char* b, int lenB){
            if ((lenA==1 && *a=='*') || (lenB==1 && *b=='*')) return true;
            if (lenA!=lenB) return false;
            for (int j=0;j<lenA;j++){
                if (tolower((unsigned char)a[j])!=tolower((unsigned char)b[j])) return false;
            }
            return true;
        }


};

}

