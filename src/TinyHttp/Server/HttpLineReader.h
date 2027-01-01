#pragma once

#include "TinyHttp/Server/HttpLogger.h"
#include "TinyHttp/Server/HttpStreamUtils.h"

namespace tinyhttp {

/**
 * @brief We read a single line. A terminating 0 is added to the string to make it
 * compliant for c string functions.
 * 
 */

class HttpLineReader {
    public:
        HttpLineReader(){}
        // reads up the the next CR LF - but never more then the indicated len. returns the number of characters read including crlf.
        // the new line is only added to the string if incl_nl is true
        virtual int readlnInternal(Stream &client, uint8_t* str, int len, bool incl_nl=true){
            int result = 0;
            is_cut_off = false;
            HttpLogger.log(Debug, "HttpLineReader::readlnInternal");
            // wait for first character
            if (!waitForData(client, FirstCharTimeout)) {
                // if we do not have any data we stop
                HttpLogger.log(Warning, "HttpLineReader::readlnInternal->no Data");
                str[0]=0;
                return 0;
            }

           // process characters until we find a new line: at most len-1
           // characters are stored, so that the terminating 0 always fits;
           // the rest of a longer line is read and dropped
           int read = 0;    // characters read, including the new line
           int stored = 0;  // characters stored in str
           while (true){
               int c = client.read();
               if (c==-1){
                   // the rest of the line might be in the next network packet
                   if (waitForData(client, NextCharTimeout)) continue;
                   break;
               }
               read++;
               if (c=='\n'){
                   if (incl_nl && stored < len-1){
                       str[stored++] = c;
                   }
                   break;
               }
               if (stored < len-1){
                   str[stored++] = c;
               } else {
                   is_cut_off = true;
               }
            }
            // remove the cr of a cr lf
            if (!incl_nl && stored>0 && str[stored-1]=='\r'){
                stored--;
            }
            str[stored]=0;
            if (is_cut_off){
               HttpLogger.log(Error, "Line cut off: %s", (const char*) str);
            }
            result = read < len ? read : len;
            return result;
        }

        /// Returns true if the last line was longer than the provided memory
        bool isCutOff(){
            return is_cut_off;
        }

    protected:
        bool is_cut_off = false;
        static const unsigned long FirstCharTimeout = 2000;
        static const unsigned long NextCharTimeout = 200;
};

}
