#pragma once
// Minimal HTTP/HTTPS fetch over WinINet for the Spark browser.
// Runs on a worker thread; never throws.

#include <string>

namespace spark {

struct FetchResult {
    bool ok = false;              // true when a page body was fetched
    long status = 0;              // HTTP status code (0 if none)
    std::string body;             // page bytes (UTF-8 expected)
    std::string final_url;        // URL after redirects
    std::string error;            // human-readable reason when ok == false
};

// Fetches url (http or https). Follows redirects. Returns ok=false with
// error set on any network/HTTP/content problem. Never throws.
FetchResult fetch_url(const std::string& url);

} // namespace spark
