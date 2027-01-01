#pragma once


#include "SPI.h"
#include "SD.h"
#include "TinyHttp/Basic/Str.h"
#include "TinyHttp/Server/HttpLogger.h"

namespace tinyhttp {

/**
 * @brief Using a SD file for stack operations on a entries which 
 * are potentially of different size.
 * 
 */
class SDStack {
    public:
        SDStack(const char* fileName, bool resume=false){
            HttpLogger.log(Info,"SDStack %s", fileName);
            this->file_name = fileName;
            if (resume) {
                File file = SD.open(fileName);
                this->max_position = file ? file.size() : 0;
                if (file) file.close();
            } else {
                this->max_position = 0;   
            }
        }

        /// Defines an alternative file name: only possible as long as the stack is empty
        bool setFileName(const char* fileName) {
            if (max_position>0) return false;
            this->file_name = fileName;
            return true;
        }

        const char* fileName() {
            return file_name.c_str();
        }

        // delete the content
        void reset() {
            if (SD.exists(file_name.c_str())) SD.remove(file_name.c_str());
            this->max_position = 0;   
            this->result_string.clear();
        }

        // push a string
        bool push(const char* data){
            if (data==nullptr) return false;
            // write with trailing 0
            return push(data, strlen(data)+1);
        }

        // adds some data and the record size to the end
        bool push(const void* data, int len){
            HttpLogger.log(Info,"SDStack %s", "push");
            // empty records are not supported
            if (data==nullptr || len<=0) return false;
            File file = openForWrite();
            if (!file){
                HttpLogger.log(Error,"SDStack::push - Could not open file: %s", file_name.c_str());
                return false;
            }
            file.seek(max_position);
            bool ok = file.write((const uint8_t*)data, len)==(size_t)len
                && file.write((const uint8_t*)&len, position_size)==(size_t)position_size;
            file.close();
            if (ok) max_position += (len + position_size);
            return ok;
        } 

        // pops data from the end. We return a pointer to an internal buffer which contains the data 
        // - if the stack is empty we return nullptr
        void* pop(int &len) {
            len = 0;
            if (max_position<=0){
                HttpLogger.log(Info,"SDStack::pop %s", "no data");
                return nullptr;
            }
            File file = SD.open(file_name.c_str());
            if (!file){
                HttpLogger.log(Error,"SDStack::pop - Could not open file: %s", file_name.c_str());
                return nullptr;
            }

            // read record length
            int record_len = 0;
            bool ok = file.seek(max_position - position_size)
                && (int)file.read((uint8_t*)&record_len, position_size)==position_size;
            int new_position = max_position - position_size - record_len;
            if (ok && record_len>0 && new_position>=0){
                // read record into buffer of string
                result_string.allocate(record_len);
                ok = file.seek(new_position)
                    && (int)file.read((uint8_t*)result_string.c_str(), record_len)==record_len;
            } else {
                ok = false;
            }
            file.close();
            if (!ok){
                HttpLogger.log(Error,"SDStack::pop %s", "invalid data");
                max_position = 0;
                return nullptr;
            }
            // update end
            max_position = new_position;
            len = record_len;
            return (void*)result_string.c_str();
        }

        // convinience function to pop for a c strings: the result is valid until the next pop
        StrView popStr() {
            HttpLogger.log(Info,"SDStack %s", "popStr");
            int len;
            return StrView((const char*)pop(len));
        }

    protected:
        Str file_name;
        const int position_size = sizeof(int);
        int max_position;
        Str result_string = Str(80);

        // FILE_WRITE replaces the file on some platforms, so we use it only for the first record
        File openForWrite() {
            if (max_position==0){
                if (SD.exists(file_name.c_str())) SD.remove(file_name.c_str());
                return SD.open(file_name.c_str(), FILE_WRITE);
            }
#ifdef ESP32
            return SD.open(file_name.c_str(), "r+");
#else
            return SD.open(file_name.c_str(), O_RDWR);
#endif
        }

};

}

