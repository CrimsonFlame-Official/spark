// HTTP/HTTPS fetch over WinINet. Synchronous by design: the browser runs
// this on a worker thread and posts the result back to the UI thread.
#include "http_win32.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <windows.h>
#include <wininet.h>

namespace spark {
namespace {

// Google and other big sites gate on the User-Agent: an unknown UA gets the
// "update your browser" page. Spark sends its own identity plus every major
// engine token (AppleWebKit, Chromium, Gecko, Safari) so sites serve their
// real pages instead of the unsupported-browser fallback — and, like the
// others list their engines, Spark lists its own: Ignite and Charcoal1.
const char* kUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0.0.0 Chromium/120.0.0.0 Gecko/20100101 "
    "Safari/537.36 Spark/0.5.0 Ignite/0.1.0 Charcoal1/1.1";

const DWORD kConnectTimeoutMs = 15000;
const DWORD kReceiveTimeoutMs = 30000;
const size_t kMaxBodyBytes = 8 * 1024 * 1024; // don't let a huge file eat RAM

std::string last_error_text(DWORD code) {
    char buf[256];
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, code, 0, buf, sizeof(buf), nullptr);
    std::string s(buf, n);
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' '))
        s.pop_back();
    return s;
}

bool has_scheme(const std::string& url, const char* scheme) {
    if (url.size() <= 8) return false;
    for (size_t i = 0; scheme[i]; ++i) {
        if (std::tolower((unsigned char)url[i]) != scheme[i]) return false;
    }
    return true;
}

// Shared fetch core. When page_only is true, non-page content types are
// rejected (the page fetcher); otherwise any bytes are accepted (images).
FetchResult fetch_impl(const std::string& url, bool page_only) {
    FetchResult r;
    r.final_url = url;
    try {
        HINTERNET session = InternetOpenA(kUserAgent, INTERNET_OPEN_TYPE_PRECONFIG,
                                          nullptr, nullptr, 0);
        if (!session) {
            r.error = "Couldn't start networking (" + last_error_text(GetLastError()) + ").";
            return r;
        }
        InternetSetOptionA(session, INTERNET_OPTION_CONNECT_TIMEOUT, (LPVOID)&kConnectTimeoutMs,
                           sizeof(kConnectTimeoutMs));
        InternetSetOptionA(session, INTERNET_OPTION_RECEIVE_TIMEOUT, (LPVOID)&kReceiveTimeoutMs,
                           sizeof(kReceiveTimeoutMs));

        DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
                      INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
        if (has_scheme(url, "https://")) flags |= INTERNET_FLAG_SECURE;

        HINTERNET req = InternetOpenUrlA(session, url.c_str(), nullptr, 0, flags, 0);
        if (!req) {
            DWORD code = GetLastError();
            r.error = "Couldn't reach that address (" + last_error_text(code) + ").";
            InternetCloseHandle(session);
            return r;
        }

        char status_buf[16] = {0};
        DWORD status_len = sizeof(status_buf);
        if (HttpQueryInfoA(req, HTTP_QUERY_STATUS_CODE, status_buf, &status_len, nullptr))
            r.status = std::atol(status_buf);

        if (r.status >= 400) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%ld", r.status);
            r.error = std::string("The server returned an error (HTTP ") + buf + ").";
            InternetCloseHandle(req);
            InternetCloseHandle(session);
            return r;
        }

        if (page_only) {
            char ctype[256] = {0};
            DWORD ctype_len = sizeof(ctype);
            if (HttpQueryInfoA(req, HTTP_QUERY_CONTENT_TYPE, ctype, &ctype_len, nullptr)) {
                std::string ct(ctype);
                std::transform(ct.begin(), ct.end(), ct.begin(),
                               [](unsigned char c) { return std::tolower(c); });
                bool page_like = ct.find("html") != std::string::npos ||
                                 ct.find("text") != std::string::npos ||
                                 ct.find("xml") != std::string::npos;
                if (!page_like) {
                    r.error = "Spark can't display that kind of file (" + std::string(ctype) + ").";
                    InternetCloseHandle(req);
                    InternetCloseHandle(session);
                    return r;
                }
            }
        }

        char final_url[2048] = {0};
        DWORD final_len = sizeof(final_url);
        if (InternetQueryOptionA(req, INTERNET_OPTION_URL, final_url, &final_len) && final_len > 1)
            r.final_url.assign(final_url, final_len - 1); // trailing NUL

        char buf[8192];
        DWORD got = 0;
        while (r.body.size() < kMaxBodyBytes &&
               InternetReadFile(req, buf, sizeof(buf), &got) && got > 0) {
            r.body.append(buf, got);
        }

        InternetCloseHandle(req);
        InternetCloseHandle(session);
        r.ok = true;
        return r;
    } catch (const std::exception& e) {
        r.ok = false;
        r.error = std::string("Something went wrong while fetching: ") + e.what();
        return r;
    } catch (...) {
        r.ok = false;
        r.error = "Something went wrong while fetching that page.";
        return r;
    }
}

} // namespace

FetchResult fetch_url(const std::string& url) {
    return fetch_impl(url, true);
}

FetchResult fetch_bytes(const std::string& url) {
    return fetch_impl(url, false);
}

std::string resolve_url(const std::string& base, const std::string& rel) {
    if (rel.empty()) return base;
    if (rel.find("://") != std::string::npos) return rel; // already absolute
    if (rel.rfind("data:", 0) == 0) return rel;             // data: URLs
    size_t scheme_end = base.find("://");
    std::string scheme = scheme_end == std::string::npos ? "https"
                                                          : base.substr(0, scheme_end);
    std::string rest = scheme_end == std::string::npos
                           ? base
                           : base.substr(scheme_end + 3);
    size_t host_end = rest.find('/');
    std::string host = host_end == std::string::npos ? rest : rest.substr(0, host_end);
    if (rel.rfind("//", 0) == 0) return scheme + ":" + rel;
    if (!rel.empty() && rel[0] == '/') return scheme + "://" + host + rel;
    // Relative to the base directory (strip the base's last path segment,
    // and any query/fragment).
    std::string path = host_end == std::string::npos ? "/" : rest.substr(host_end);
    size_t q = path.find_first_of("?#");
    if (q != std::string::npos) path = path.substr(0, q);
    size_t slash = path.rfind('/');
    std::string dir = slash == std::string::npos ? "/" : path.substr(0, slash + 1);
    return scheme + "://" + host + dir + rel;
}

} // namespace spark
