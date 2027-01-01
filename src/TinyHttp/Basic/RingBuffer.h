#pragma once

#include "stddef.h"
#include "stdint.h"
#include "TinyHttp/Basic/Vector.h"

namespace tinyhttp {

/**
 * @brief Implementation of a Simple Circular Buffer. Instead of comparing the position of the read
 * and write pointer in order to figure out if we still have characters available or space left to
 * write we keep track of the actual length which is easier to follow. The memory is managed by a
 * Vector.
 */

class RingBuffer {
    public:
        RingBuffer(int size=512){
            buffer.resize(size);
        }

        RingBuffer(const RingBuffer&) = delete;
        RingBuffer& operator=(const RingBuffer&) = delete;

        // move assignment: we just exchange the data
        RingBuffer& operator=(RingBuffer&& in){
            buffer.swap(in.buffer);
            int tmp = actual_len; actual_len = in.actual_len; in.actual_len = tmp;
            tmp = actual_read_pos; actual_read_pos = in.actual_read_pos; in.actual_read_pos = tmp;
            tmp = actual_write_pos; actual_write_pos = in.actual_write_pos; in.actual_write_pos = tmp;
            return *this;
        }

        // available to read
        int available() {
            return actual_len;
        }

        int availableToWrite() {
            return buffer.size() - actual_len;
        }

        // reads a single character and makes it availble on the buffer
        int read() {
            int result = peek();
            if (result>-1){
                actual_read_pos++;
                actual_len--;    
            }
            // wrap to the start 
            if (actual_read_pos>=buffer.size()){
                actual_read_pos = 0;
            }
            return result;
        }
    
        int read(uint8_t *str, int len){
            for (int j=0;j<len;j++){
                int current = read();
                if (current<0){
                    return j;
                }
                str[j] = current;
            }
            return len;
        }
    

        // peeks the actual character
        int peek() {
            int result = -1;
            if (actual_len>0){
                result = (uint8_t) buffer[actual_read_pos];
            }
            return result;
        };

        size_t write(uint8_t ch) {
            int result = 0;
            if (actual_len<buffer.size()){
                buffer[actual_write_pos] = ch;
                actual_write_pos++;
                actual_len++;
                if (actual_write_pos>=buffer.size()) {
                     actual_write_pos = 0;
                } 
                result = 1;
            }
            return result;
        }

        size_t write(uint8_t *str, int len) {
            for (int j=0;j<len;j++){
                int result = write(str[j]);
                if (result==0){
                    return j;
                }
            }
            return len;
        }


 
    protected:
        Vector<char> buffer{0};
        int actual_len = 0;
        int actual_read_pos = 0;
        int actual_write_pos = 0;

};

}

