#pragma once

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "Stream.h"

namespace tinyhttp {

/**
 * @brief Supported log levels
 * 
 */
enum LogLevel { 
    Debug,
    Info, 
    Warning, 
    Error
};

static const char* const HttpLogLevelStr[] = {"Debug","Info","Warning","Error"};

/**
 * @brief Logger that writes messages dependent on the log level
 * 
 */

class HttpLoggerClass {
    public:
        HttpLoggerClass()= default;
        
        // activate the logging
        virtual void begin(Stream& out, LogLevel level=Error){
            this->log_stream_ptr = &out;
            this->log_level = level;
        }

        void setLevel(LogLevel l){
            log_level = l;
        }

        // checks if the logging is active
        virtual bool isLogging(){
            return log_stream_ptr!=nullptr;
        }

        /// Print log message
        void log(LogLevel current_level, const char *fmt...) {
            if (current_level >= log_level && log_stream_ptr!=nullptr&& fmt!=nullptr){
                char log_buffer[200];
                int pos = snprintf(log_buffer, sizeof(log_buffer), "TinyHttp - %s:     ", HttpLogLevelStr[current_level]);
                va_list arg;
                va_start(arg, fmt);
                vsnprintf(log_buffer + pos, sizeof(log_buffer) - pos, fmt, arg);
                va_end(arg);
                log_stream_ptr->println(log_buffer);
            }
        }


    protected:
        Stream *log_stream_ptr=&Serial;
        LogLevel log_level = Warning;  

};

/**
 * @brief Provides the memory for the common logger. This is a template, because in a header only library the
 * static data of a template can be defined in the header and exists only once in the program.
 */
template <class T>
struct HttpLoggerInstance {
    static HttpLoggerClass logger;
};

template <class T>
HttpLoggerClass HttpLoggerInstance<T>::logger;

/// The logger which is used by all classes and files. Messages of global objects which are constructed
/// before the logger are ignored.
static HttpLoggerClass &HttpLogger = HttpLoggerInstance<void>::logger;

}
