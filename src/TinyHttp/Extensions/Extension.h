#pragma once

#include "TinyHttp/Basic/List.h"

namespace tinyhttp {

// forward declaration
class HttpServer;

/**
 * @brief The HttpServer supports the registraiton of Extensions to 
 * implement some additional functionalry which is not supported in
 * the basic impelementation. E.g SD support.
 *
 * The handlers which are registered in open() are removed from the server when the extension
 * is destroyed.
 */
class Extension {
    friend class HttpServer;

    public:
        Extension() = default;
        /// A copy is not registered
        Extension(const Extension&) {}
        Extension& operator=(const Extension&) { return *this; }

        virtual ~Extension() {
            unregister();
        }

        virtual void open(HttpServer *server) {}
    
    protected:
        virtual void doLoop() {}

        /// Removes the extension from all servers: call this in the destructor of your subclass if the server must
        /// not use it any more while its data is released
        void unregister() {
            while (!registrations.empty()){
                Registration registration = registrations.back();
                registrations.pop_back();
                registration.remove(registration.server, this);
            }
        }

    private:
        /**
         * @brief Server which uses this extension. The server provides the callback, so that
         * this header does not depend on the HttpServer
         */
        struct Registration {
            HttpServer *server = nullptr;
            void (*remove)(HttpServer *server, Extension *extension) = nullptr;
        };
        List<Registration> registrations;

};

}

