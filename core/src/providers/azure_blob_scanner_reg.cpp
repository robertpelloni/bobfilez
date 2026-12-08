#include "fo/core/engine.hpp"
#include "fo/core/interfaces.hpp"

#ifdef FO_HAVE_AZURE_STORAGE
#include "fo/core/providers/azure_blob_scanner.hpp"
#include "fo/core/crt_compat.hpp"
#endif

namespace fo::core {

void register_scanner_azure() {
#ifdef FO_HAVE_AZURE_STORAGE
    Registry<IFileScanner>::instance().add("azure", []() {
        // env_lookup returns a pointer into ONE thread_local buffer whose
        // lifetime ends at the next env_lookup call (see crt_compat.hpp).
        // Calling it twice before copying makes the first pointer alias
        // the second value — this exact pattern silently fed the
        // container name in as the connection string (every Azure scan
        // failed with WinHTTP "12005: The URL is invalid" because the
        // resolved URL had no host). Copy each value out immediately.
        std::string connection_str;
        if (const char* conn = fo::core::env_lookup("AZURE_STORAGE_CONNECTION_STRING")) {
            connection_str = conn;
        }
        std::string container;
        if (const char* cont = fo::core::env_lookup("AZURE_CONTAINER")) {
            container = cont;
        }
        return std::make_unique<AzureBlobScanner>(connection_str, container);
    });
#endif
}

} // namespace fo::core
