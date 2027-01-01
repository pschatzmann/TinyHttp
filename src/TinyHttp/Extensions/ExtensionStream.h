#pragma once

#include "Stream.h"
#include "TinyHttp/Extensions/Extension.h"
#include "TinyHttp/Server/HttpLock.h"
#include "TinyHttp/Server/HttpStreamedMultiOutput.h"
#include "TinyHttp/Extensions/ExtensionStreamBasic.h"
#include "TinyHttp/Basic/RingBuffer.h"
#include "TinyHttp/Basic/Vector.h"

namespace tinyhttp {

/**
 * @brief Extension which implements the Arduino Stream functionality. Instead of writing to Serial you can
 * write to a ExtensionStream object and look at the streamed output in your web browser. 
 * Single characters are collected in a simple ring buffer, which is sent by the server loop or by flush().
 *
 * If no client is connected, text is recorded in the history (see historySize) and binary data is ignored.
 */

class ExtensionStream : public Stream, public Extension  {
    public:
        /// Default Constructor
        ExtensionStream(const char* url, TinyMethodID action,  const char* mime, const char* startHtml=nullptr, const char* endHtml=nullptr, int bufferSize=256, int historySize=1024)
        : out(mime, startHtml, endHtml, historySize), ext(url, out, action), ring_buffer(bufferSize) {
            HttpLogger.log(Info,"ExtensionStream");
        }

        /// Alternative way to provide data by reading from another stream
        ExtensionStream(const char* url, const char* mime, Stream &source)
        : out(mime), ext(url, out, T_GET), ring_buffer(0) {
            pAltSource = &source;
        }

        ExtensionStream(const ExtensionStream&) = delete;
        ExtensionStream& operator=(const ExtensionStream&) = delete;

        /// Defines a standard reply header - which can be binary data
        void setReplyHeader(StrView &header){
            ext.setReplyHeader(header);
        }

        // delegate processing to ExtensionStreamBasic
        virtual void open(HttpServer *server){     
            HttpLogger.log(Info,"ExtensionStream %s","open");
            ext.open(server);
            is_open = true;
        }

        int available() {
            return 0;
        }
        /// This stream is write only
        int read() {
            return -1;
        }
        int read(char* str, int len){
            return 0;
        }

        int peek() {
            return -1;
        };

        /// Sends the collected characters
        void flush() {
            HttpLockGuard guard(lock);
            int len = ring_buffer.available();
            if (len>0 && isAccepting(true)) {
                work_buffer.resize(len);
                len = ring_buffer.read(work_buffer.data(), len);
                out.write(work_buffer.data(), len);
            }
        };

        using Print::write;

        size_t write(uint8_t chr) override {
            HttpLockGuard guard(lock);
            if (ring_buffer.availableToWrite()==0){
                flush();
            }
            // without ring buffer we write directly
            if (pAltSource!=nullptr || ring_buffer.availableToWrite()==0) return write(&chr, 1);
            return ring_buffer.write(chr);            
        }

        size_t write(const uint8_t *str, size_t len) override {
            HttpLockGuard guard(lock);
            if (!isAccepting(true)) return 0;
            flush();
            return out.write((uint8_t*)str, len);
        }

        using Print::print;

        size_t print(const char str[]){
            HttpLockGuard guard(lock);
            if (!isAccepting(false)) return 0;
            flush();
            return out.print(str);
        }

        /// Writes the string with a line break: this is a <br> for html
        size_t println(const char str[]){
            HttpLockGuard guard(lock);
            if (!isAccepting(false)) return 0;
            flush();
            return out.println(str);
        }

        size_t println(char str[]){
            return println((const char*)str);
        }

        size_t println(){
            return println("");
        }

        /// Writes a number, String etc with a line break
        template <class T>
        size_t println(const T &value){
            HttpLockGuard guard(lock);
            size_t result = print(value);
            println();
            return result;
        }

        /// Writes a number with the indicated base or number of decimals
        template <class T>
        size_t println(const T &value, int format){
            HttpLockGuard guard(lock);
            size_t result = print(value, format);
            println();
            return result;
        }

        int availableForWrite() {
            return out.availableForWrite();
        }

        /// Checks if we have any open clients
        virtual bool isOpen(){
            return is_open && out.isOpen();
        }

    protected:
        HttpLock lock;
        HttpStreamedMultiOutput out;
        ExtensionStreamBasic ext;
        RingBuffer ring_buffer; 
        Vector<uint8_t> work_buffer{0};
        Stream *pAltSource=nullptr;
        bool is_open=false;
        static const int MaxCopySize = 1024;

        // Without any client we can only process the data if it is recorded
        bool isAccepting(bool isWrite){
            return out.isOpen() || out.isHistoryActive(isWrite);
        }

        virtual void doLoop() override {
            HttpLockGuard guard(lock);
            flush();
            // only do something after open
            if (isOpen()){
                copyFromAltSource(); // optinally
                ext.doLoop();
            }
        }

        void copyFromAltSource() {
            if (pAltSource!=nullptr){
                // read only what is available, to prevent that we have to wait
                int len = pAltSource->available();
                if (len<=0) return;
                work_buffer.resize(len<MaxCopySize ? len : MaxCopySize);
                size_t bytesRead = pAltSource->readBytes(work_buffer.data(), work_buffer.size());
                if (bytesRead>0) out.write(work_buffer.data(), bytesRead);
            }
        }

};

}

