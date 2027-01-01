#pragma once
#include <assert.h>
#include <stddef.h>
#include "TinyHttp/Basic/AllocatorPSRAM.h"

namespace tinyhttp {

/**
 * @brief Vector implementation which provides the most important methods as defined by std::vector. This class it is quite handy 
 * to have and most of the times quite better then dealing with raw c arrays.
 *
 * On the ESP32 and Raspberry Pi Pico the data is stored in PSRAM if it is available: the (stateless) allocator can be replaced with
 * the help of the second template parameter.
 *
 * @author Phil Schatzmann
 * @copyright GPLv3
 * @tparam T type of the entries
 * @tparam A allocator
 **/

template <class T, class A = AllocatorPSRAM<T>>
class Vector {
  public:
  /**
   *   @brief Iterator for the Vector class
   *
   *   by Phil Schatzmann
   **/

    class iterator {
      protected:
        T *ptr = nullptr;
        size_t pos_ = 0;
      public:
        inline iterator(){
        }
        inline iterator(T* parPtr, size_t pos){
          this->ptr = parPtr;
          this->pos_ = pos;
        }
        // copy constructor
        inline iterator(const iterator &copyFrom){
          ptr = copyFrom.ptr;
          pos_ = copyFrom.pos_;
        }
        inline iterator operator++(int n) {
          iterator result(*this);
          ptr++;
          pos_++;
          return result;
        }
        inline iterator operator++() {
          ptr++;
          pos_++;
          return *this;
        }
        inline iterator operator--(int n) {
          iterator result(*this);
          ptr--;
          pos_--;
          return result;
        }
        inline iterator operator--() {
          ptr--;
          pos_--;
          return *this;
        }
        inline iterator operator+(int offset) {
          return iterator(ptr+offset, pos_+offset);
        }
        inline bool operator==(iterator it) {
          return ptr == it.getPtr();
        }
        inline bool operator<(iterator it) {
          return ptr < it.getPtr();
        }
        inline bool operator<=(iterator it) {
          return ptr <= it.getPtr();
        }
        inline bool operator>(iterator it) {
          return ptr > it.getPtr();
        }
        inline bool operator>=(iterator it) {
          return ptr >= it.getPtr();
        }
        inline bool operator!=(iterator it) {
          return ptr != it.getPtr();
        }
        inline T &operator*() {
          return *ptr;
        }
        inline T *getPtr() {
          return ptr;
        }
        inline size_t pos() {
          return pos_;
        }
        inline size_t operator-(iterator it) {
          return (ptr - it.getPtr());
        }

    };

    // default constructor
    inline Vector(int len = 20) {
      resize_internal(len, false);
    }

    // allocate size and initialize array
    inline Vector(int size, T value) {
      resize(size);
      for (int j=0;j< size;j++){
        p_data[j] = value;
      }
    }

    // copy constructor
    inline Vector(const Vector<T, A> &copyFrom) {
      copy_from(copyFrom);
    }

    // move constructor
    inline Vector(Vector<T, A> &&moveFrom) {
      swap(moveFrom);
    }
    
    // legacy constructor with pointer range
    inline Vector(T *from, T *to) {
      this->len = to - from; 
      resize_internal(this->len, false);
      for (int j=0;j<this->len;j++){
        p_data[j] = from[j];
      }
    }

    inline  ~Vector() {
      delete_array(p_data, bufferLen);
    }

    inline void clear() {
      len = 0;
    }
    
    inline int size() {
      return len;
    }
    
    inline bool empty() {
        return size()==0;
    }

    inline void push_back(T value){
      grow(len+1);
      p_data[len] = value;
      len++;
    }

    inline void push_front(T value){
      grow(len+1);
      for (int j=len;j>0;j--){
        p_data[j] = static_cast<T&&>(p_data[j-1]);
      }
      p_data[0] = value;
      len++;
    }

    inline void pop_back(){
        if (len>0) {
          len--;
        }
    }

    inline void pop_front(){
        if (len>0) {
          remove_at(0);
        }
    }


    inline void assign(iterator v1, iterator v2) {
        size_t newLen = v2 - v1; 
        resize_internal(newLen, false);
        this->len = newLen;
        int pos = 0;
        for (auto ptr = v1; ptr != v2; ptr++) {
            p_data[pos++] = *ptr;
        }    
    }

    inline void assign(size_t number, T value) {
        resize_internal(number, false);
        this->len = number;
        for (size_t j=0;j<number;j++){
            p_data[j]=value;
        }
    }

    inline void swap(Vector<T, A> &in){
      // save data
      T *dataCpy = p_data;
      int bufferLenCpy = bufferLen;
      int lenCpy = len;
      // swap this
      p_data = in.p_data;
      len = in.len;
      bufferLen = in.bufferLen;
      // swp in
      in.p_data = dataCpy;
      in.len = lenCpy;
      in.bufferLen = bufferLenCpy;
    }

    inline T &operator[](int index) {
      assert(p_data!=nullptr);
      return p_data[index];
    }

    inline Vector<T, A> &operator=(const Vector<T, A> &copyFrom) {
      if (this != &copyFrom) copy_from(copyFrom);
      return *this;
    }

    inline Vector<T, A> &operator=(Vector<T, A> &&moveFrom) {
      swap(moveFrom);
      return *this;
    }

    inline T &operator[] (const int index) const {
      return p_data[index];
    }

    // changes the size and sets all entries to the indicated value
    inline bool resize(int newSize, T value){
      bool result = resize(newSize);
      for (int j=0;j<len;j++){
        p_data[j]=value;
      }
      return result;
    }

    inline void shrink_to_fit() {
        resize_internal(this->len, true, true);
    }

    int capacity(){
      return this->bufferLen;
    }

    // changes the size: returns true if the size was different. Added entries have the default value
    inline bool resize(int newSize){
        if (newSize<0) newSize = 0;
        int oldSize = this->len;
        resize_internal(newSize, true);
        for (int j=oldSize;j<newSize;j++){
          p_data[j] = T();
        }
        this->len = newSize;        
        return this->len!=oldSize;
    }
                       
    inline iterator begin(){
      return iterator(p_data, 0);
    }

    inline T& back(){
      return *iterator(p_data+(len-1), len-1);
    }

    inline iterator end(){
      return iterator(p_data+len, len);
    }

    // removes a single element
    inline void erase(iterator it) {
      int pos = it.pos();
      if (pos<len){
          remove_at(pos);
      }
    }

    T* data(){
      return p_data;
    }

  protected:
    int bufferLen = 0;
    int len = 0;
    T *p_data = nullptr;

    inline void copy_from(const Vector<T, A> &copyFrom) {
      resize_internal(copyFrom.len, false);
      for (int j=0;j<copyFrom.len;j++){
        p_data[j] = copyFrom.p_data[j];
      }
      this->len = copyFrom.len;
    }

    // removes the entry and closes the gap
    inline void remove_at(int pos) {
      for (int j=pos;j<len-1;j++){
        p_data[j] = static_cast<T&&>(p_data[j+1]);
      }
      // release the resources of the unused entry at the end
      p_data[len-1] = T();
      len--;
    }

    // allocates and constructs the entries
    inline T* new_array(int size) {
      T* result = A().allocate(size);
      for (int j=0;j<size;j++){
        new (static_cast<void*>(result+j)) T;
      }
      return result;
    }

    // destroys the entries and releases the memory
    inline void delete_array(T* data, int size) {
      if (data==nullptr) return;
      for (int j=0;j<size;j++){
        data[j].~T();
      }
      A().deallocate(data, size);
    }

    // provides additional space, so that we do not need to allocate for each added entry
    inline void grow(int newSize) {
      if (newSize>bufferLen && p_data!=nullptr){
        int extended = bufferLen + bufferLen / 2;
        resize_internal(newSize > extended ? newSize : extended, true);
      } else {
        resize_internal(newSize, true);
      }
    }

    inline void resize_internal(int newSize, bool copy, bool shrink=false)  {
      if (newSize<=0){
        // no memory is needed for an empty vector
        if (shrink){
          delete_array(p_data, bufferLen);
          p_data = nullptr;
          bufferLen = 0;
        }
        return;
      }
      if (newSize>bufferLen || this->p_data==nullptr ||shrink){
        T* oldData = p_data;
        int oldBufferLen = bufferLen;
        this->p_data = new_array(newSize);
        this->bufferLen = newSize;  
        if (oldData != nullptr) {
          if (copy){
            for (int j=0;j<len && j<newSize;j++){
              p_data[j] = static_cast<T&&>(oldData[j]);
            }
          }
          delete_array(oldData, oldBufferLen);
        }  
      }
    }
};

}