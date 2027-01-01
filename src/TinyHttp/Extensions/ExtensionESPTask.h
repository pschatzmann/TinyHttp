#pragma once

#include "Arduino.h"
#include "TinyHttp/Extensions/Extension.h"
#include "TinyHttp/Server/HttpServer.h"

namespace tinyhttp {

/**
 * @brief Extension which which supports RTOS Tasks. We start a task for the HttpServer so that we do not
 * need to call doLoop() in the loop processing of the sketch any more.
 *
 * You can register handlers and write to an ExtensionStream while the task is running. The handlers are
 * called by the task.
 */

class ExtensionESPTask : public Extension {

    public:
        ExtensionESPTask(int stackSize=50000, int priority=3, int core=1, int delayAfterProcess=5){
            task_priority = priority;
            stack_size = stackSize;
            core_no = core;
            delay_after_process = delayAfterProcess;
        }

        ExtensionESPTask(const ExtensionESPTask&) = delete;
        ExtensionESPTask& operator=(const ExtensionESPTask&) = delete;

        ~ExtensionESPTask(){
            stop();
        }

        virtual void open(HttpServer *server) {
            HttpLogger.log(Info,"ExtensionESPTask %s", "open");
            stop();
            p_server = server;
            is_stop = false;
            is_running = true;

            BaseType_t xReturned = xTaskCreatePinnedToCore( 
                task,                 /* global Task function. */
                "ExtensionESPTask",   /* String with name of task. */
                stack_size,           /* Stack size in bytes. */
                this,                 /* Parameter passed as input of the task */
                task_priority,        /* Priority of the task. */
                &xHandle,             /* Task handle. */
                // some processors have only one core
                core_no < portNUM_PROCESSORS ? core_no : tskNO_AFFINITY);

            if( xReturned != pdPASS ){
                is_running = false;
                HttpLogger.log(Error, "The task could not be created");
            } else {
                HttpLogger.log(Info, "task created");
            }
        };

        /// Ends the task after the actual request has been processed. If this is called by a handler we can
        /// not wait for the end
        void stop(){
            is_stop = true;
            if (is_running && xTaskGetCurrentTaskHandle()==xHandle) return;
            while (is_running) delay(1);
        }

        HttpServer *server(){
            return p_server;
        }

        int getDelay() {
            return delay_after_process;
        }

    protected:
        TaskHandle_t xHandle = 0;
        int stack_size;
        int task_priority;
        int core_no;
        int delay_after_process;
        HttpServer *p_server = nullptr;
        volatile bool is_stop = false;
        volatile bool is_running = false;

        // Background Processing
        static void task(void* info){
            ExtensionESPTask *self = (ExtensionESPTask*)info;
            while(!self->is_stop){
                HttpServer *server = self->server();
                if (server!=nullptr && *server){
                    server->doLoop();
                    // give others a chance to do some processing
                    delay(self->getDelay()>0 ? self->getDelay() : 1);
                } else {
                    // the server has not been started yet
                    delay(50);
                }                
            }            
            // self must not be used any more after this
            self->is_running = false;
            vTaskDelete(nullptr);
        }

};

}

