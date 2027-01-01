#pragma once

#include "Basic/List.h"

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
            while (!registrations.empty()){
                Registration registration = registrations.back();
                registrations.pop_back();
                registration.remove(registration.server, this);
            }
        }

        virtual void open(HttpServer *server) {}
    
    protected:
        virtual void doLoop() {}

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

