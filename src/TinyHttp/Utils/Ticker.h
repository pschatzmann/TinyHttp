#pragma once

#include "Arduino.h"
#include "TinyHttp/Basic/List.h"
#include "TinyHttp/Server/HttpLogger.h"

namespace tinyhttp {

/**
 * @brief Information for each scheduled ticker request
 */
struct TickerEntry {
    // all times are in ms and calculated with 32 bits, so that an overflow of millis() has no impact
    uint32_t refTime = 0;   // start of the waiting time
    uint32_t waitMs = 0;    // we execute the callback when this time has passed
    uint32_t repeatMs = 0;
    uint32_t endMs = 0;
    bool hasEnd = false;
    void(*callback)(void*) = nullptr;
    void *ctx = nullptr;
    int id = 0;
    bool active = true;
};

const long UNDEFINED_SCHEDULE = -1;

/**
 * @brief A Simple Ticker which executes a callback function in defined
 * intervalls. The callback can schedule and stop entries.
 * 
 */
class Ticker {

    public:
        /// The parameter is not used any more: finished entries are removed by doLoop()
        Ticker(int cleanupSchedule=60000){}

        virtual ~Ticker() = default;

        /// Schedule and starts the execution of the callback: startMs and endMs are absolute times which
        /// are based on millis()
        int schedule(long repeatMs, void(*callback)(void*), long startMs= UNDEFINED_SCHEDULE, long endMs = UNDEFINED_SCHEDULE, void* ctx = nullptr ) {
            TickerEntry entry;
            entry.refTime = now();
            entry.repeatMs = repeatMs > 0 ? repeatMs : 0;
            // a start in the past (and 0) is executed immediately
            if (startMs != UNDEFINED_SCHEDULE && startMs != 0){
                int32_t wait = (int32_t)((uint32_t)startMs - entry.refTime);
                entry.waitMs = wait > 0 ? wait : 0;
            }
            entry.hasEnd = endMs != UNDEFINED_SCHEDULE;
            entry.endMs = (uint32_t)endMs;
            entry.callback = callback;
            entry.ctx = ctx;
            entry.id = next_id++;
            entries.push_back(entry);
            return entry.id;
        }

        /// stops the execution of the callback
        void stop(int id){
            for(auto it = entries.begin(); it != entries.end(); ++it) {
                if ((*it).id==id){
                    (*it).active = false;
                    return;
                }
            }
        }

        /// stops the execution of all callbacks
        void stopAll(){
            for(auto it = entries.begin(); it != entries.end(); ++it) {
                (*it).active = false;
            }
        }

        /// please call this method in your loop()
        void doLoop() {
            // it might be called by a callback
            loop_depth++;
            uint32_t time = now();
            for(auto it = entries.begin(); it != entries.end(); ++it) {
                TickerEntry &entry = *it;
                if (entry.active && entry.hasEnd && (int32_t)(time - entry.endMs) > 0){
                    entry.active = false;
                }
                if (entry.active && time - entry.refTime >= entry.waitMs){
                    // reschedule to new time
                    entry.refTime = time;
                    entry.waitMs = entry.repeatMs;
                    // execute callback
                    if (entry.callback!=nullptr) entry.callback(entry.ctx);
                } 
            }
            loop_depth--;
            if (loop_depth==0) cleanup();
        }

    protected:
        List<TickerEntry> entries;
        int next_id = 0;
        int loop_depth = 0;

        /// Provides the actual time in ms
        virtual uint32_t now() {
            return millis();
        }

        /// Removes the finished entries
        void cleanup() {
            for (int pos=(int)entries.size()-1; pos>=0; pos--) {
                if (!entries[pos].active) entries.erase(entries.begin()+pos);
            }
        }

};

}

