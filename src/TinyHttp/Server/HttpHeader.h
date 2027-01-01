#pragma once

#include "Client.h"
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Basic/Vector.h"
#include "TinyHttp/Server/Url.h"
#include "TinyHttp/Server/HttpLogger.h" 
#include "TinyHttp/Server/HttpLineReader.h" 

namespace tinyhttp {

// Class Configuration
// Default for the maximum length of a received line (incl. the terminating 0): longer lines are cut
// off. The memory is only allocated for headers which are read: see HttpHeader::setMaxLineLength()
const int MaxHeaderLineLength = 1024;
// The header lines are provided by the other side: so we need to limit the used memory
const int MaxHeaderLines = 50;

// Define relevant header content
static const char* const CONTENT_TYPE = "Content-Type";
static const char* const CONTENT_LENGTH = "Content-Length";
static const char* const CONNECTION = "Connection";
static const char* const CON_CLOSE = "close";
static const char* const CON_KEEP_ALIVE = "keep-alive";
static const char* const TRANSFER_ENCODING = "Transfer-Encoding";
static const char* const CHUNKED = "chunked";
static const char* const ACCEPT = "Accept";
static const char* const ACCEPT_ALL = "*/*";
static const char* const SUCCESS = "Success";
static const char* const USER_AGENT = "User-Agent";
static const char* const DEFAULT_AGENT = "Mozilla/5.0 (compatible; Googlebot/2.1; +http://www.google.com/bot.html)";
static const char* const HOST_C = "Host";
static const char* const ACCEPT_ENCODING = "Accept-Encoding";
static const char* const IDENTITY = "identity";
static const char* const LOCATION = "Location";
static const char* const UPGRADE = "Upgrade";
static const char* const WEBSOCKET = "websocket";
static const char* const SEC_WEBSOCKET_KEY = "Sec-WebSocket-Key";
static const char* const SEC_WEBSOCKET_ACCEPT = "Sec-WebSocket-Accept";
static const char* const SEC_WEBSOCKET_VERSION = "Sec-WebSocket-Version";
static const char* const SEC_WEBSOCKET_PROTOCOL = "Sec-WebSocket-Protocol";


/**
 * @brief Http methods incl. the ones of WebDAV. T_ANY can be used to register a handler for all methods
 */
enum TinyMethodID {T_UNDEFINED, T_GET, T_HEAD, T_POST, T_PUT, T_DELETE, T_TRACE, T_OPTIONS, T_CONNECT, T_PATCH,
    T_PROPFIND, T_PROPPATCH, T_MKCOL, T_COPY, T_MOVE, T_LOCK, T_UNLOCK, T_ANY};
static const char* const methods[] = {"?","GET","HEAD","POST","PUT","DELETE","TRACE","OPTIONS","CONNECT","PATCH",
    "PROPFIND","PROPPATCH","MKCOL","COPY","MOVE","LOCK","UNLOCK","*",nullptr};

/**
 * @brief A individual key - value header line 
 * 
 */
struct HttpHeaderLine {
    Str key;
    Str value;
    bool active = false;
};

/**
 * @brief In a http request and reply we need to process header information. With this API
 * we can define and query the header information. The individual header lines are stored
 * in a list. This is the common functionality for the HttpRequest and HttpReplyHeader
 * subclasses
 * 
 */
class HttpHeader {
    public:
        HttpHeader(){
            HttpLogger.log(Debug,"HttpHeader");
           // set default values
            protocol_str = "HTTP/1.1";
            url_path = "/";
            status_msg = "";
        }
        virtual ~HttpHeader(){
            HttpLogger.log(Debug,"~HttpHeader");
        }

        /// clears the data - usually we do not delete but we just set the active flag
        HttpHeader& clear(bool activeFlag=true) {
            is_written = false;
            is_chunked = false;
            url_path = "/";
            if (activeFlag){
                for (auto it = lines.begin() ; it != lines.end(); ++it){
                    (*it).active = false;
                }
            } else {
                lines.clear();
            }
            return *this;
        }

        HttpHeader& put(const char* key, const char* value){
            if (value!=nullptr && key!=nullptr){
                setLine(key, strlen(key), value, strlen(value));
            } else {
                HttpLogger.log(Info,"HttpHeader::put - ignored because the %s is null", key==nullptr ? "key" : "value");
            }
            return *this;
        }

        /// adds a new line to the header - e.g. for content size
        HttpHeader& put(const char* key, int value){
            char number[12];
            snprintf(number, sizeof(number), "%d", value);
            return put(key, (const char*)number);
        }

        /// adds a  received new line to the header
        HttpHeader& put(const char* line){
            HttpLogger.log(Debug,"HttpHeader::put -> %s", line==nullptr ? "" : line);
            const char* colon = line==nullptr ? nullptr : strchr(line, ':');
            if (colon==nullptr){
                HttpLogger.log(Warning,"HttpHeader::put - invalid line ignored: %s", line==nullptr ? "" : line);
                return *this;
            }
            // white space around the key and value is not relevant
            const char* key_end = colon;
            while (isBlank(*line)) line++;
            while (key_end>line && isBlank(key_end[-1])) key_end--;
            const char* value = colon+1;
            while (isBlank(*value)) value++;
            const char* value_end = value+strlen(value);
            while (value_end>value && isBlank(value_end[-1])) value_end--;
            if (key_end<=line){
                HttpLogger.log(Warning,"HttpHeader::put - line without key ignored");
                return *this;
            }
            setLine(line, key_end-line, value, value_end-value);
            return *this;
        }

        // determines a header value with the key
        const char* get(const char* key){
            for (auto it = lines.begin() ; it != lines.end(); ++it){
                HttpHeaderLine &line = *it;
                if (line.key.equalsIgnoreCase(key)){
                    return line.active ? line.value.c_str() : nullptr;
                }
            }
            return nullptr;
        }

        /// Checks if the header line with the key contains the value: it might be a comma separated list
        bool contains(const char* key, const char* value){
            return listContains(get(key), value);
        }

        /// Checks if a comma separated list contains the value: upper and lower case is not relevant
        static bool listContains(const char* list, const char* value) {
            if (list==nullptr || value==nullptr) return false;
            size_t value_len = strlen(value);
            while (*list!=0) {
                while (*list==' ' || *list=='\t' || *list==',') list++;
                size_t len = strcspn(list, ",");
                size_t end = len;
                while (end>0 && (list[end-1]==' ' || list[end-1]=='\t')) end--;
                if (end==value_len && end>0 && isSame(list, value, end)) return true;
                list += len;
            }
            return false;
        }

        // reads a single header line: returns 0 if there was no data
        int readLine(Client &in, char* str, int len){
            int result = reader.readlnInternal(in, (uint8_t*) str, len, false);
            HttpLogger.log(Info,"HttpHeader::readLine -> %s",str);
            return result;
        }

        /// Defines the maximum time in ms to wait for the first line in read()
        void setTimeout(unsigned long timeout){
            read_timeout = timeout;
        }

        /// Defines the maximum length of a received line (incl. the terminating 0): longer lines are cut off
        void setMaxLineLength(int len){
            max_line_length = len<2 ? 2 : len;
            // the memory is allocated when it is needed
            line_buffer.clear();
            line_buffer.shrink_to_fit();
        }

        /// Provides the maximum length of a received line (incl. the terminating 0)
        int maxLineLength(){
            return max_line_length;
        }

        /// Returns true if the first line (with the url of the request) was longer than the maximum length
        bool isFirstLineCutOff(){
            return is_first_line_cut_off;
        }

        // adds a single header line to the output
        void writeHeaderLine(Str &out,HttpHeaderLine *header ){
            if (header==nullptr){
                HttpLogger.log(Info,"HttpHeader::writeHeaderLine: the value must not be null");
                return;
            }
            if (!header->active){
                HttpLogger.log(Info,"HttpHeader::writeHeaderLine %s - not active", header->key.c_str());
                return;
            }
            if (header->value.c_str() == nullptr){
                HttpLogger.log(Info,"HttpHeader::writeHeaderLine - ignored because value is null");
                return;
            }

            out += header->key.c_str();
            out += ": ";
            out += header->value.c_str();
            out += CRLF;
            HttpLogger.log(Info,"writeHeaderLine -> %s: %s", header->key.c_str(), header->value.c_str());

            // marke as processed
            header->active = false;
        }
        

        const char* urlPath() {
            return url_path.c_str(); 
        }

        const char* protocol() {
            return protocol_str.c_str(); 
        }

        TinyMethodID method(){
            return method_id;
        }

        const char* accept(){
            return get(ACCEPT);
        }

        int statusCode() {
            return status_code;
        }

        const char* statusMessage() {
            return status_msg.c_str();
        }

        bool isChunked(){
            // the value is automatically set from the reply
            return is_chunked;
        }

        // reads the full header from the request (stream)
        void read(Client &in) {
            HttpLogger.log(Info,"HttpHeader::read");
            // remove all existing value
            clear();
            status_code = 0;
            method_id = T_UNDEFINED;
            is_first_line_cut_off = false;
            char* line = lineBuffer();
            // wait for the first line
            unsigned long start = millis();
            while (in.available()<=0){
                if (!in.connected() || millis()-start >= read_timeout){
                    HttpLogger.log(Warning, "HttpHeader::read - no data");
                    return;
                }
                delay(1);
            }
            readLine(in, line, max_line_length);
            is_first_line_cut_off = reader.isCutOff();
            parse1stLine(line);
            // the header ends with an empty line
            while (readLine(in, line, max_line_length)>0 && line[0]!=0){
                put(line); 
            }
        }

        // writes the full header to the indicated HttpStreamedMultiOutput stream
        void write(Client &out){
            HttpLogger.log(Info,"HttpHeader::write");
            // we use a single write, because this might lead to a separate network packet
            Str header(256);
            write1stLine(header);
            for (auto it = lines.begin() ; it != lines.end(); ++it){
                writeHeaderLine(header, &(*it));
            }
            // end with empty line
            header += CRLF;
            writeAll(out, (const uint8_t*)header.c_str(), header.length());
            out.flush();
            is_written = true;
        }

        // automatically create new lines
        void setAutoCreateLines(bool is_auto_line){
            create_new_lines = is_auto_line;
        }
        /// returns true if status code >=200 and < 300
        bool isValidStatus() {
            return status_code >= 200 && status_code < 300;
        }

        bool isRedirectStatus() {
            return status_code >= 300 && status_code < 400;
        }


    protected:
        int status_code = T_UNDEFINED;
        bool is_written = false;
        bool is_chunked = false;
        bool create_new_lines = true;
        TinyMethodID method_id = T_UNDEFINED;
        unsigned long read_timeout = HttpIOTimeout;
        // we store the values on the heap. this is acceptable because we just have one instance for the
        // requests and one for the replys: which needs about 2*100 bytes 
        Str protocol_str = Str(10);
        Str url_path = Str(70);
        Str status_msg = Str(20);
        List<HttpHeaderLine> lines;
        HttpLineReader reader;
        int max_line_length = MaxHeaderLineLength;
        Vector<char> line_buffer{0};
        bool is_first_line_cut_off = false;
        const char* CRLF = "\r\n";

        static bool isSame(const char* a, const char* b, size_t len) {
            for (size_t j=0;j<len;j++) {
                if (tolower((unsigned char)a[j])!=tolower((unsigned char)b[j])) return false;
            }
            return true;
        }

        static bool isBlank(char c){
            return c==' ' || c=='\t';
        }

        // provides the memory for a received line: it is only allocated once
        char* lineBuffer(){
            if (line_buffer.size()!=max_line_length) line_buffer.resize(max_line_length);
            return line_buffer.data();
        }

        static bool isSameKey(Str &key, const char* other, int len){
            if (key.length()!=len) return false;
            for (int j=0;j<len;j++){
                if (tolower((unsigned char)key[j])!=tolower((unsigned char)other[j])) return false;
            }
            return true;
        }

        // adds or replaces a line
        void setLine(const char* key, int keyLen, const char* value, int valueLen){
            HttpHeaderLine *hl = headerLine(key, keyLen);
            if (hl==nullptr){
                HttpLogger.log(create_new_lines ? Error : Debug,"HttpHeader::put - did not add HttpHeaderLine for %.*s", keyLen, key);
                return;
            }
            if (valueLen>0){
                hl->value.substring(value, 0, valueLen);
            } else {
                hl->value = "";
            }
            hl->active = true;
            HttpLogger.log(Debug,"HttpHeader::put '%s' : %s", hl->key.c_str(), hl->value.c_str());

            // names and encodings are not case sensitive; chunked is always the last encoding
            if (hl->key.equalsIgnoreCase(TRANSFER_ENCODING) && hl->value.endsWithIgnoreCase(CHUNKED)){
                HttpLogger.log(Info,"HttpHeader::put -> is_chunked!!!");
                this->is_chunked = true;
            }
        }

        // gets or creates a header line by key
        HttpHeaderLine *headerLine(const char* key, int len) {
            HttpHeaderLine *unused = nullptr;
            for (auto it = lines.begin() ; it != lines.end(); ++it){
                HttpHeaderLine &line = *it;
                if (isSameKey(line.key, key, len)) return &line;
                if (!line.active && unused==nullptr) unused = &line;
            }
            if (!create_new_lines) return nullptr;
            // use the memory of a line which is not needed any more
            if (unused==nullptr){
                if (lines.size()>=(size_t)MaxHeaderLines) return nullptr;
                lines.push_back(HttpHeaderLine());
                unused = &lines.back();
            }
            unused->key.substring(key, 0, len);
            return unused;
        }

        TinyMethodID getMethod(const char* line){
            // the method must be followed by a space
            for (int j=T_GET; j<T_ANY;j++){
                int len = strlen(methods[j]);
                if (strncmp(methods[j],line,len)==0 && (line[len]==' ' || line[len]==0)){
                    return (TinyMethodID) j;
                }
            }
            return T_UNDEFINED;
        }

        virtual void write1stLine(Str &out) = 0;
        virtual void parse1stLine(const char *line) = 0;

     
};

/**
 * @brief Reading and writing of Http Requests
 * 
 */
class HttpRequestHeader : public HttpHeader {
    public:
        // Defines the action id, url path and http version for an request
        HttpHeader& setValues(TinyMethodID id, const char* urlPath, const char* protocol=nullptr){
            this->method_id = id;
            this->url_path = urlPath;
            
            HttpLogger.log(Info,"HttpRequestHeader::setValues - path: %s",this->url_path.c_str());
            if (protocol!=nullptr){
                this->protocol_str = protocol;
            }
            return *this;
        }

        // action path protocol
        void write1stLine(Str &out){
            out += methods[this->method_id];
            out += " ";
            out += this->url_path.c_str();
            out += " ";
            out += this->protocol_str.c_str();
            out += CRLF;
            HttpLogger.log(Info,"HttpRequestHeader::write1stLine:  %s", out.c_str());
        }

        // parses the requestline 
        // Request-Line = Method SP Request-URI SP HTTP-Version CRLF
        void parse1stLine(const char *line){
            HttpLogger.log(Info,"HttpRequestHeader::parse1stLine %s", line);
            StrView line_str(line);
            int space1 = line_str.indexOf(" ");
            int space2 = line_str.indexOf(" ", space1+1);
            if (space2<0){
                space2 = line_str.length();
            }

            this->method_id = getMethod(line);
            this->protocol_str.substring(line_str, space2+1, line_str.length());
            this->url_path.substring(line_str,space1+1,space2);
            this->url_path.trim();
  
            HttpLogger.log(Info,"->method: %s", methods[this->method_id]);
            HttpLogger.log(Info,"->protocol: %s", protocol_str.c_str());
            HttpLogger.log(Info,"->url_path: %s", url_path.c_str());
        }

};

/**
 * @brief Reading and Writing of Http Replys
 * 
 */
class HttpReplyHeader : public HttpHeader  {
    public:
        // defines the values for the rely
        void setValues(int statusCode, const char* msg="", const char* protocol=nullptr){
            HttpLogger.log(Info,"HttpReplyHeader::setValues %d", statusCode);
            status_msg = msg;
            status_code = statusCode;
            if (protocol!=nullptr){
                this->protocol_str = protocol;
            }
        }

        // reads the final chunked reply headers 
        void readExt(Client &in) {
            HttpLogger.log(Info,"HttpReplyHeader::readExt");
            char* line = lineBuffer();
            while (readLine(in, line, max_line_length)>0 && line[0]!=0){
                put(line);
            }
        }

        // HTTP-Version SP Status-Code SP Reason-Phrase CRLF
        void write1stLine(Str &out){
            out += this->protocol_str.c_str();
            out += " ";
            out += this->status_code;
            out += " ";
            out += this->status_msg.c_str();
            out += CRLF;
            HttpLogger.log(Info,"HttpReplyHeader::write1stLine: %s", out.c_str());
        }


        // HTTP-Version SP Status-Code SP Reason-Phrase CRLF
        // we just update the pointers to point to the correct position in the
        // http_status_line
        void parse1stLine(const char *line){
            HttpLogger.log(Info,"HttpReplyHeader::parse1stLine %s",line);
            StrView line_str(line);
            int space1 = line_str.indexOf(' ',0);
            int space2 = line_str.indexOf(' ',space1+1);

            // save http version 
            if (space1<0){
                status_msg = "";
                return;
            }
            protocol_str.substring(line_str,0,space1);

            // find response status code after the first space
            status_code = atoi(line+space1+1);

            // get reason-phrase after last SP
            if (space2<0){
                status_msg = "";
            } else {
                status_msg.substring(line_str, space2+1, line_str.length());
            }
        }

};

}
