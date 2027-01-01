#pragma once

#include "TinyHttp/Server/HttpChunkWriter.h"
#include "TinyHttp/Server/HttpLock.h"
#include "TinyHttp/Server/HttpStreamedOutput.h"
#include "TinyHttp/Server/HttpNetwork.h"
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Str.h"

namespace tinyhttp {

/**
 * @brief Generic HttpStreamedMultiOutput Class which handles multicast streaming. 
 * We can optionally define some default (e.g. html) content that will be written at the beginning
 * and at the end of the streaming session to the client.
 * 
 * The output (write, print ...) functions are sending the same output to all open clients.
 *
 * The latest output can be recorded in a history, which is sent to new clients. Data from write() is only
 * recorded for text mime types.
 * 
 * We automatically manage all the clients which are open and clean up the closed clients to
 * release the memory.
 */

class HttpStreamedMultiOutput : public HttpStreamedOutput {
    public:
        HttpStreamedMultiOutput(const char* mime, const char* startHtml = nullptr, const char* endHtml = nullptr, int maxHistoryLength=0) {
            HttpLogger.log(Info,"HttpStreamedMultiOutput");
            this->start = startHtml;
            this->end = endHtml;
            this->mime_type = mime;
            this->max_history_length = maxHistoryLength;
            StrView mime_str(mime);
            is_text = mime_str.startsWith("text/");
            // in html a new line is not visible
            line_end = mime_str.contains("html") ? "<br>" : "\n";
        }

        HttpStreamedMultiOutput(const HttpStreamedMultiOutput&) = delete;
        HttpStreamedMultiOutput& operator=(const HttpStreamedMultiOutput&) = delete;

        // provides the mime type
        virtual const char* mime() {
            return mime_type;
        }

        // checks if the client is valid
        virtual bool isValid(const HttpConnection &client){
            return client.connected();
        }

        // content that is written when the request is opened
        virtual void open(const HttpConnection &client){
            open(client, nullptr, 0);
        }

        // the header is only written to the new client and before any other output
        virtual void open(const HttpConnection &client, const uint8_t* header, int headerLen){
            HttpLogger.log(Info,"HttpStreamedMultiOutput::open");
            HttpLockGuard guard(lock);
            if (client.connected()){
                // we handle only valid clents
                if (start!=nullptr) {
                    writer.writeChunk(client, start);
                }
                if (history.length()>0) {
                    writer.writeChunk(client, history.c_str(), history.length());  
                }
                if (header!=nullptr) {
                    writer.writeChunk(client, (const char*)header, headerLen);
                }

                // add a copy of the client to list of open clients
                HttpLogger.log(Info,"new client");
                clients.push_back(client);
            }
        }


        // checks if we have any open clients
       virtual bool isOpen(){
            HttpLockGuard guard(lock);
            cleanup();
            return !clients.empty(); 
        }

        /// Returns true if the output is recorded even if there is no open client
        bool isHistoryActive(bool isWrite){
            return max_history_length>0 && (is_text || !isWrite);
        }

        // end processing by wr
        virtual void close() {
            HttpLockGuard guard(lock);
            for (auto i = clients.begin(); i != clients.end(); ++i) {
                HttpConnection &client = *i;
                if (isValid(client)){
                    writer.writeChunk(client, end);
                    writer.writeEnd(client);
                } 
                client.stop();
            }    
            clients.clear();
        }

        /// Do not accept any writes if we are not connected
        virtual int availableForWrite() {
            return isOpen() ? 1024 : 0;
        }


        // write the content to the HttpStreamedMultiOutput
        virtual size_t write( uint8_t *content, int len){
            return writeAllClients((const char*)content, len, nullptr, is_text);
        }

        // writes a string 
        virtual size_t print(const char* str){
            return writeAllClients(str, str==nullptr ? 0 : strlen(str), nullptr, true);
        }

        // writes a line which terminates with a line break: <br> for html, otherwise a new line
        virtual size_t println(const char* str){
            return writeAllClients(str, str==nullptr ? 0 : strlen(str), line_end, true);
        }

        // actually we do nothing here - but some subclasses might
        virtual void doLoop(){
        }

    protected:
        HttpChunkWriter writer;
        HttpLock lock;
        List<HttpConnection> clients;
        Str history;
        int max_history_length;
        const char *start = nullptr;
        const char *end = nullptr;
        const char *mime_type = nullptr;
        const char *line_end = nullptr;
        bool is_text = false;

        // writes the data to all clients: we give up on clients which do not accept it
        size_t writeAllClients(const char* str, int len, const char* lineEnd, bool isHistory){
            HttpLockGuard guard(lock);
            if (str==nullptr || len<0) len = 0;
            int end_len = lineEnd==nullptr ? 0 : strlen(lineEnd);
            cleanup();
            for (auto i = clients.begin(); i != clients.end(); ++i) {
                HttpConnection &client = *i;
                if (writer.writeChunk(client, str, len, lineEnd, end_len) != len+end_len){
                    HttpLogger.log(Warning,"HttpStreamedMultiOutput::write failed");
                    client.stop();
                }
            }
            if (isHistory) addHistory(str, len, lineEnd, end_len);
            return len;
        }

        // clenaup closed clients
        void cleanup() {
            for (int pos=(int)clients.size()-1; pos>=0; pos--) {
                if (!isValid(clients[pos])){
                    HttpLogger.log(Info,"HttpStreamedMultiOutput::closed");
                    clients.erase(clients.begin()+pos);
                }
            }
        }


        /// adds the data to the history - removes the oldest lines
        void addHistory(const char* data, int len, const char* lineEnd, int endLen){
            if (max_history_length<=0 || len+endLen<=0) return;
            // make space
            while (history.length()>0 && len+endLen > max_history_length-history.length()){
                int pos = endOfFirstLine();
                if (pos>0){
                    history << pos;
                } else {
                    history.set("");
                }
            }
            // add to history if it is not too big
            if (len+endLen <= max_history_length){
                // allocate the memory only once
                history.setCapacity(max_history_length);
                history.add(data, len);
                history.add(lineEnd, endLen);
            }
        }

        /// provides the position after the first line break: -1 if there is none
        int endOfFirstLine(){
            int br = history.indexOf("<br>");
            int nl = history.indexOf("\n");
            if (br>=0 && (nl<0 || br<nl)) return br+4;
            return nl>=0 ? nl+1 : -1;
        }

};

}
