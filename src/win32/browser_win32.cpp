// Spark browser for Windows: a real Win32 GUI web browser.
// Address bar + Go, WinINet fetching on a worker thread, history,
// GDI painting of Ignite paint commands, scrolling, error pages.
// The window stays open until the user closes it.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <wtypes.h>
#include <gdiplus.h>
#include <objidl.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "spark.h"
#include "http_win32.h"

namespace {

const int kToolbarH = 36;
const int kMargin = 6;
const UINT WM_SPARK_NAV_DONE = WM_APP + 1;
const UINT WM_SPARK_GO = WM_APP + 2;
const UINT WM_SPARK_IMG_DONE = WM_APP + 3;

enum {
    IDC_NAV_BACK = 101,
    IDC_NAV_FWD = 102,
    IDC_ADDR = 103,
    IDC_GO = 104,
};

// ---------------------------------------------------------------- helpers

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string escape_html(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
        }
    }
    return out;
}

// ------------------------------------------------------------ CSS colors

const std::map<std::string, COLORREF>& named_colors() {
    static const std::map<std::string, COLORREF> k = {
        {"black", RGB(0, 0, 0)},       {"silver", RGB(192, 192, 192)},
        {"gray", RGB(128, 128, 128)},  {"grey", RGB(128, 128, 128)},
        {"white", RGB(255, 255, 255)}, {"maroon", RGB(128, 0, 0)},
        {"red", RGB(255, 0, 0)},       {"purple", RGB(128, 0, 128)},
        {"fuchsia", RGB(255, 0, 255)}, {"magenta", RGB(255, 0, 255)},
        {"green", RGB(0, 128, 0)},     {"lime", RGB(0, 255, 0)},
        {"olive", RGB(128, 128, 0)},   {"yellow", RGB(255, 255, 0)},
        {"navy", RGB(0, 0, 128)},      {"blue", RGB(0, 0, 255)},
        {"teal", RGB(0, 128, 128)},    {"cyan", RGB(0, 255, 255)},
        {"aqua", RGB(0, 255, 255)},    {"orange", RGB(255, 165, 0)},
        {"pink", RGB(255, 192, 203)},  {"brown", RGB(165, 42, 42)},
        {"gold", RGB(255, 215, 0)},    {"indigo", RGB(75, 0, 130)},
        {"violet", RGB(238, 130, 238)}, {"turquoise", RGB(64, 224, 208)},
        {"salmon", RGB(250, 128, 114)}, {"khaki", RGB(240, 230, 140)},
        {"tan", RGB(210, 180, 140)},   {"beige", RGB(245, 245, 220)},
        {"ivory", RGB(255, 255, 240)}, {"lavender", RGB(230, 230, 250)},
        {"coral", RGB(255, 127, 80)},  {"crimson", RGB(220, 20, 60)},
        {"chocolate", RGB(210, 105, 30)}, {"tomato", RGB(255, 99, 71)},
        {"skyblue", RGB(135, 206, 235)}, {"steelblue", RGB(70, 130, 180)},
        {"slategray", RGB(112, 128, 144)}, {"slategrey", RGB(112, 128, 144)},
        {"darkgray", RGB(169, 169, 169)}, {"darkgrey", RGB(169, 169, 169)},
        {"lightgray", RGB(211, 211, 211)}, {"lightgrey", RGB(211, 211, 211)},
        {"dimgray", RGB(105, 105, 105)}, {"dimgrey", RGB(105, 105, 105)},
        {"darkred", RGB(139, 0, 0)},   {"darkgreen", RGB(0, 100, 0)},
        {"darkblue", RGB(0, 0, 139)},  {"midnightblue", RGB(25, 25, 112)},
        {"royalblue", RGB(65, 105, 225)}, {"dodgerblue", RGB(30, 144, 255)},
        {"seagreen", RGB(46, 139, 87)}, {"forestgreen", RGB(34, 139, 34)},
        {"olivedrab", RGB(107, 142, 35)}, {"darkorange", RGB(255, 140, 0)},
        {"orangered", RGB(255, 69, 0)}, {"hotpink", RGB(255, 105, 180)},
        {"deeppink", RGB(255, 20, 147)}, {"plum", RGB(221, 160, 221)},
        {"orchid", RGB(218, 112, 214)}, {"sienna", RGB(160, 82, 45)},
        {"peru", RGB(205, 133, 63)},   {"wheat", RGB(245, 222, 179)},
        {"linen", RGB(250, 240, 230)}, {"mistyrose", RGB(255, 228, 225)},
        {"aliceblue", RGB(240, 248, 255)}, {"ghostwhite", RGB(248, 248, 255)},
        {"whitesmoke", RGB(245, 245, 245)}, {"snow", RGB(255, 250, 250)},
    };
    return k;
}

COLORREF parse_css_color(const std::string& in, COLORREF fallback) {
    std::string s = in;
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (s.empty()) return fallback;
    if (s[0] == '#') {
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        if (s.size() == 4) {
            int r = hex(s[1]), g = hex(s[2]), b = hex(s[3]);
            if (r >= 0 && g >= 0 && b >= 0)
                return RGB(r * 17, g * 17, b * 17);
        } else if (s.size() == 7) {
            int r1 = hex(s[1]), r2 = hex(s[2]), g1 = hex(s[3]), g2 = hex(s[4]),
                b1 = hex(s[5]), b2 = hex(s[6]);
            if (r1 >= 0 && r2 >= 0 && g1 >= 0 && g2 >= 0 && b1 >= 0 && b2 >= 0)
                return RGB(r1 * 16 + r2, g1 * 16 + g2, b1 * 16 + b2);
        }
        return fallback;
    }
    auto it = named_colors().find(s);
    return it != named_colors().end() ? it->second : fallback;
}

// ------------------------------------------------------------------ state

struct BrowserState {
    HWND hwnd = nullptr;
    HWND hwnd_back = nullptr;
    HWND hwnd_fwd = nullptr;
    HWND hwnd_addr = nullptr;
    HWND hwnd_go = nullptr;
    HFONT font = nullptr;
    WNDPROC addr_old_proc = nullptr;

    spark::SparkRuntime runtime;
    bool page_loaded = false;
    int page_cx = 800;
    int page_cy = 600;
    int scroll_y = 0;
    int content_h = 0;

    std::vector<std::string> history;
    int history_pos = -1;

    int nav_generation = 0; // worker results older than this are discarded
    bool nav_is_new = false;

    // Current page URL (after redirects), used to resolve relative image
    // and form-action URLs.
    std::string page_url;
    // Decoded images by absolute URL, and URLs with a fetch in flight.
    std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>> img_cache;
    std::set<std::string> img_fetching;
    int img_generation = 0; // image results older than this are discarded
    // The <input> with keyboard focus (nullptr when none).
    std::shared_ptr<ignite::Node> focused_input;
};

const char* kStartPage = R"SPARKHTML(
<html><head><title>Welcome to Spark</title><style>
body { background: #ffffff; color: #222222; }
h1 { color: #c0392b; }
.card { background: #f4f4f4; border: 1px solid #cccccc; padding: 12px; }
.addr { color: #1a5fb4; }
</style></head><body>
<h1>Welcome to Spark</h1>
<div class="card">
<p>Spark is a web browser built from scratch: its own HTML/CSS layout engine
(Ignite) and its own JavaScript engine (Charcoal1).</p>
<p>Type a URL in the address bar above and press Enter.</p>
<p class="addr">Try: https://example.com</p>
</div>
</body></html>
)SPARKHTML";

std::string make_error_html(const std::string& title, const std::string& message) {
    return std::string("<html><head><title>") + escape_html(title) +
           "</title><style>"
           "body { background: #ffffff; color: #222222; }"
           "h1 { color: #c0392b; }"
           ".box { background: #f7f7f7; border: 1px solid #cccccc; padding: 16px; }"
           "</style></head><body><div class=\"box\"><h1>" +
           escape_html(title) + "</h1><p>" + escape_html(message) +
           "</p><p>Type another address above to keep browsing.</p>"
           "</div></body></html>";
}

std::string normalize_url(std::string s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    s = s.substr(b, e - b + 1);
    if (s.find("://") == std::string::npos) s = "https://" + s;
    return s;
}

// --------------------------------------------------------------- chrome

void set_address_text(BrowserState* st, const std::string& utf8) {
    SetWindowTextW(st->hwnd_addr, utf8_to_wide(utf8).c_str());
}

std::string get_address_text(BrowserState* st) {
    int n = GetWindowTextLengthW(st->hwnd_addr);
    std::wstring w(n + 1, 0);
    GetWindowTextW(st->hwnd_addr, &w[0], n + 1);
    w.resize(n);
    return wide_to_utf8(w);
}

void update_title(BrowserState* st) {
    std::string t = st->runtime.page_title();
    std::wstring w = t.empty() ? L"Spark" : utf8_to_wide(t) + L" - Spark";
    SetWindowTextW(st->hwnd, w.c_str());
}

void update_history_buttons(BrowserState* st) {
    EnableWindow(st->hwnd_back, st->history_pos > 0 ? TRUE : FALSE);
    EnableWindow(st->hwnd_fwd,
                 (st->history_pos + 1 < (int)st->history.size()) ? TRUE : FALSE);
}

void update_scrollbar(BrowserState* st) {
    int content = 0;
    for (auto& c : st->runtime.last_paint())
        content = std::max(content, (int)(c.y + c.h));
    st->content_h = content;
    int max_pos = std::max(0, content - st->page_cy);
    st->scroll_y = std::min(st->scroll_y, max_pos);
    SCROLLINFO si = {sizeof(si)};
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = content;
    si.nPage = (UINT)st->page_cy;
    si.nPos = st->scroll_y;
    SetScrollInfo(st->hwnd, SB_VERT, &si, TRUE);
    ShowScrollBar(st->hwnd, SB_VERT, content > st->page_cy ? TRUE : FALSE);
}

void scroll_by(BrowserState* st, int delta) {
    int max_pos = std::max(0, st->content_h - st->page_cy);
    int ny = std::min(std::max(0, st->scroll_y + delta), max_pos);
    if (ny == st->scroll_y) return;
    st->scroll_y = ny;
    SetScrollPos(st->hwnd, SB_VERT, ny, TRUE);
    InvalidateRect(st->hwnd, nullptr, FALSE);
}

// Renders html through the full Spark pipeline. Never throws: render
// failures degrade to an error page so the window never vanishes.
void render_body(BrowserState* st, const std::string& html) {
    st->focused_input = nullptr;
    try {
        st->runtime.set_viewport_size(std::max(50.0, (double)st->page_cx),
                                      std::max(50.0, (double)st->page_cy));
        st->runtime.load_html(html);
        st->runtime.run_page_scripts(10000);
        st->page_loaded = true;
    } catch (const std::exception& e) {
        try {
            st->runtime.load_html(make_error_html("Page error", e.what()));
            st->page_loaded = true;
        } catch (...) {
        }
    } catch (...) {
        try {
            st->runtime.load_html(make_error_html("Page error", "This page could not be rendered."));
            st->page_loaded = true;
        } catch (...) {
        }
    }
    st->scroll_y = 0;
    update_title(st);
    update_scrollbar(st);
    update_history_buttons(st);
    InvalidateRect(st->hwnd, nullptr, TRUE);
}

// ---------------------------------------------------------------- fetch

struct NavJob {
    HWND hwnd;
    std::string url;
    int generation;
};

DWORD WINAPI fetch_thread(LPVOID param) {
    std::unique_ptr<NavJob> job(static_cast<NavJob*>(param));
    spark::FetchResult* res = nullptr;
    try {
        res = new spark::FetchResult(spark::fetch_url(job->url));
    } catch (...) {
        res = new spark::FetchResult();
        res->error = "Something went wrong while fetching that page.";
    }
    if (!PostMessage(job->hwnd, WM_SPARK_NAV_DONE, (WPARAM)job->generation, (LPARAM)res))
        delete res;
    return 0;
}

void start_fetch(BrowserState* st, const std::string& url) {
    st->nav_generation++;
    SetWindowTextW(st->hwnd, L"Loading... - Spark");
    NavJob* job = new NavJob{st->hwnd, url, st->nav_generation};
    HANDLE h = CreateThread(nullptr, 0, fetch_thread, job, 0, nullptr);
    if (h) {
        CloseHandle(h);
    } else {
        delete job;
        st->nav_generation++;
        render_body(st, make_error_html("Couldn't load this page",
                                        "The browser couldn't start the download."));
    }
}

void navigate_new(BrowserState* st, const std::string& raw) {
    std::string url = normalize_url(raw);
    if (url.empty()) return;
    st->img_generation++; // drop in-flight image fetches for the old page
    st->history.resize(st->history_pos + 1);
    st->history.push_back(url);
    st->history_pos = (int)st->history.size() - 1;
    set_address_text(st, url);
    st->nav_is_new = true;
    start_fetch(st, url);
    update_history_buttons(st);
}

void navigate_history(BrowserState* st, int new_pos) {
    if (new_pos < 0 || new_pos >= (int)st->history.size() || new_pos == st->history_pos)
        return;
    st->history_pos = new_pos;
    set_address_text(st, st->history[new_pos]);
    st->nav_is_new = false; // history entries keep their stored URL
    start_fetch(st, st->history[new_pos]);
    update_history_buttons(st);
}

void on_nav_done(BrowserState* st, int generation, spark::FetchResult* res) {
    std::unique_ptr<spark::FetchResult> hold(res);
    if (generation != st->nav_generation) return; // a newer navigation won
    if (res->ok) {
        if (!res->final_url.empty()) {
            st->page_url = res->final_url;
            set_address_text(st, res->final_url);
            if (st->nav_is_new && st->history_pos >= 0 &&
                st->history_pos < (int)st->history.size())
                st->history[st->history_pos] = res->final_url;
        }
        render_body(st, res->body);
    } else {
        render_body(st, make_error_html("Couldn't load this page", res->error));
    }
    st->nav_is_new = false;
}

// ---------------------------------------------------------------- images

struct ImgJob {
    HWND hwnd;
    std::string url;
    int generation;
};

struct ImgResult {
    std::string url;
    std::string bytes;
    bool ok = false;
};

DWORD WINAPI img_fetch_thread(LPVOID param) {
    std::unique_ptr<ImgJob> job(static_cast<ImgJob*>(param));
    ImgResult* res = new ImgResult();
    res->url = job->url;
    try {
        spark::FetchResult fetched = spark::fetch_bytes(job->url);
        res->ok = fetched.ok;
        res->bytes = fetched.body;
    } catch (...) {
        res->ok = false;
    }
    if (!PostMessage(job->hwnd, WM_SPARK_IMG_DONE, (WPARAM)job->generation,
                     (LPARAM)res))
        delete res;
    return 0;
}

void start_img_fetch(BrowserState* st, const std::string& abs_url) {
    if (st->img_cache.count(abs_url) || st->img_fetching.count(abs_url)) return;
    st->img_fetching.insert(abs_url);
    ImgJob* job = new ImgJob{st->hwnd, abs_url, st->img_generation};
    HANDLE h = CreateThread(nullptr, 0, img_fetch_thread, job, 0, nullptr);
    if (h) {
        CloseHandle(h);
    } else {
        delete job;
        st->img_fetching.erase(abs_url);
    }
}

void on_img_done(BrowserState* st, int generation, ImgResult* res) {
    std::unique_ptr<ImgResult> hold(res);
    if (generation != st->img_generation) return; // a newer page won
    st->img_fetching.erase(res->url);
    if (!res->ok || res->bytes.empty()) return;
    // Decode on the UI thread (GDI+ objects live here).
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, res->bytes.size());
    if (!mem) return;
    void* p = GlobalLock(mem);
    if (!p) {
        GlobalFree(mem);
        return;
    }
    memcpy(p, res->bytes.data(), res->bytes.size());
    GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) != S_OK) {
        GlobalFree(mem);
        return;
    }
    std::unique_ptr<Gdiplus::Bitmap> bmp(
        Gdiplus::Bitmap::FromStream(stream));
    stream->Release();
    if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
        st->img_cache[res->url] = std::move(bmp);
        InvalidateRect(st->hwnd, nullptr, FALSE);
    }
}

// ---------------------------------------------------------------- forms

std::string url_encode(const std::string& s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~') {
            out += (char)c;
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += kHex[(c >> 4) & 0xF];
            out += kHex[c & 0xF];
        }
    }
    return out;
}

// Builds the GET target for a form and navigates to it. POST forms are
// not supported yet (the fetcher is GET-only).
void submit_form(BrowserState* st,
                 const std::shared_ptr<ignite::Node>& element) {
    spark::SparkRuntime::FormData fd = st->runtime.form_data(element);
    if (!fd.has_form) return;
    std::string method = fd.method;
    std::transform(method.begin(), method.end(), method.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (method != "get" && !method.empty()) return;
    std::string query;
    for (auto& f : fd.fields) {
        if (!query.empty()) query += '&';
        query += url_encode(f.first) + "=" + url_encode(f.second);
    }
    std::string target;
    if (fd.action.empty()) {
        // No action: submit to the current page URL (path, no query).
        target = st->page_url;
        size_t q = target.find('?');
        if (q != std::string::npos) target = target.substr(0, q);
        size_t h = target.find('#');
        if (h != std::string::npos) target = target.substr(0, h);
    } else {
        target = spark::resolve_url(st->page_url, fd.action);
    }
    if (!query.empty()) {
        target += (target.find('?') == std::string::npos) ? "?" : "&";
        target += query;
    }
    st->focused_input = nullptr;
    navigate_new(st, target);
}

// ---------------------------------------------------------------- paint

void paint_page(BrowserState* st, HDC hdc) {
    RECT client;
    GetClientRect(st->hwnd, &client);
    RECT page = {0, kToolbarH, client.right, client.bottom};

    // Page background.
    HBRUSH white = (HBRUSH)GetStockObject(WHITE_BRUSH);
    FillRect(hdc, &page, white);

    HFONT old_font = (HFONT)SelectObject(hdc, st->font);
    int old_bkmode = SetBkMode(hdc, TRANSPARENT);

    int yoff = kToolbarH - st->scroll_y;
    for (auto& cmd : st->runtime.last_paint()) {
        int x = (int)cmd.x;
        int y = (int)cmd.y + yoff;
        int w = (int)cmd.w;
        int h = (int)cmd.h;
        if (w <= 0 || h <= 0) continue;
        // Skip anything fully outside the page area.
        if (y + h < kToolbarH || y > client.bottom) continue;
        switch (cmd.type) {
            case ignite::PaintCmdType::FillRect: {
                HBRUSH br = CreateSolidBrush(parse_css_color(cmd.color, RGB(255, 255, 255)));
                RECT r = {x, y, x + w, y + h};
                FillRect(hdc, &r, br);
                DeleteObject(br);
                break;
            }
            case ignite::PaintCmdType::DrawText: {
                if (cmd.text.empty()) break;
                SetTextColor(hdc, parse_css_color(cmd.color, RGB(0, 0, 0)));
                std::wstring t = utf8_to_wide(cmd.text);
                RECT r = {x, y, x + w, y + h};
                DWORD fmt = DT_TOP | DT_NOPREFIX | DT_WORDBREAK;
                if (cmd.text_align == "center") fmt |= DT_CENTER;
                else if (cmd.text_align == "right") fmt |= DT_RIGHT;
                else fmt |= DT_LEFT;
                DrawTextW(hdc, t.c_str(), (int)t.size(), &r, fmt);
                break;
            }
            case ignite::PaintCmdType::DrawBorder: {
                HBRUSH br = CreateSolidBrush(parse_css_color(cmd.color, RGB(0, 0, 0)));
                RECT r = {x, y, x + w, y + h};
                FrameRect(hdc, &r, br);
                DeleteObject(br);
                break;
            }
            case ignite::PaintCmdType::DrawImage: {
                if (cmd.image_url.empty()) break;
                std::string abs_url =
                    spark::resolve_url(st->page_url, cmd.image_url);
                auto it = st->img_cache.find(abs_url);
                if (it != st->img_cache.end() && it->second) {
                    Gdiplus::Graphics g(hdc);
                    g.DrawImage(it->second.get(), x, y, w, h);
                } else {
                    start_img_fetch(st, abs_url);
                    // Placeholder while the image loads: a light box.
                    HBRUSH br = CreateSolidBrush(RGB(238, 238, 238));
                    RECT r = {x, y, x + w, y + h};
                    FillRect(hdc, &r, br);
                    DeleteObject(br);
                }
                break;
            }
            case ignite::PaintCmdType::DrawInput: {
                // Search box / text field: fill, border, text. Colors come
                // from the element's style (dark pages get a dark box).
                HBRUSH bg = CreateSolidBrush(parse_css_color(
                    cmd.bg_color, RGB(255, 255, 255)));
                RECT r = {x, y, x + w, y + h};
                FillRect(hdc, &r, bg);
                DeleteObject(bg);
                HBRUSH br = CreateSolidBrush(RGB(180, 180, 180));
                FrameRect(hdc, &r, br);
                DeleteObject(br);
                std::string shown = cmd.text;
                COLORREF tc = parse_css_color(cmd.fg_color, RGB(0, 0, 0));
                if (shown.empty() && !cmd.placeholder.empty()) {
                    shown = cmd.placeholder;
                    tc = RGB(140, 140, 140);
                }
                if (!shown.empty()) {
                    SetTextColor(hdc, tc);
                    std::wstring t = utf8_to_wide(shown);
                    RECT tr = {x + 8, y, x + w - 8, y + h};
                    DrawTextW(hdc, t.c_str(), (int)t.size(), &tr,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                                  DT_NOPREFIX | DT_END_ELLIPSIS);
                }
                break;
            }
            case ignite::PaintCmdType::DrawButton: {
                // Button: fill, border, centered label.
                HBRUSH bg = CreateSolidBrush(parse_css_color(
                    cmd.bg_color, RGB(248, 249, 250)));
                RECT r = {x, y, x + w, y + h};
                FillRect(hdc, &r, bg);
                DeleteObject(bg);
                HBRUSH br = CreateSolidBrush(RGB(200, 200, 200));
                FrameRect(hdc, &r, br);
                DeleteObject(br);
                if (!cmd.text.empty()) {
                    SetTextColor(hdc,
                                 parse_css_color(cmd.fg_color, RGB(30, 30, 30)));
                    std::wstring t = utf8_to_wide(cmd.text);
                    DrawTextW(hdc, t.c_str(), (int)t.size(), &r,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE |
                                  DT_NOPREFIX);
                }
                break;
            }
        }
    }

    // Focused text input: blue outline + caret at the end of the text.
    if (st->focused_input) {
        double fx, fy, fw, fh;
        if (st->runtime.element_rect(st->focused_input, fx, fy, fw, fh)) {
            int x = (int)fx;
            int y = (int)fy + yoff;
            int w = (int)fw;
            int h = (int)fh;
            if (w > 0 && h > 0 && y + h >= kToolbarH && y <= client.bottom) {
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(26, 115, 232));
                HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, x, y, x + w, y + h);
                SelectObject(hdc, old_br);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);
                // Caret after the current value.
                std::string val;
                if (st->focused_input->type() == ignite::NodeType::Element) {
                    val = static_cast<ignite::ElementNode*>(st->focused_input.get())
                              ->get_attribute("value");
                }
                std::wstring wv = utf8_to_wide(val);
                SIZE sz = {0, 0};
                GetTextExtentPoint32W(hdc, wv.c_str(), (int)wv.size(), &sz);
                int cx = x + 8 + (int)sz.cx;
                HPEN caret = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
                HPEN old_caret = (HPEN)SelectObject(hdc, caret);
                MoveToEx(hdc, cx, y + 5, nullptr);
                LineTo(hdc, cx, y + h - 5);
                SelectObject(hdc, old_caret);
                DeleteObject(caret);
            }
        }
    }

    SetBkMode(hdc, old_bkmode);
    SelectObject(hdc, old_font);
}

// --------------------------------------------------------------- layout

void layout_toolbar(BrowserState* st, int width) {
    int y = (kToolbarH - 24) / 2;
    int x = kMargin;
    MoveWindow(st->hwnd_back, x, y, 34, 24, TRUE);
    x += 34 + kMargin;
    MoveWindow(st->hwnd_fwd, x, y, 34, 24, TRUE);
    x += 34 + kMargin;
    int go_w = 56;
    int addr_w = std::max(80, width - x - go_w - kMargin * 2);
    MoveWindow(st->hwnd_addr, x, y, addr_w, 24, TRUE);
    MoveWindow(st->hwnd_go, x + addr_w + kMargin, y, go_w, 24, TRUE);
}

// ------------------------------------------------------- window proc

LRESULT CALLBACK addr_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    BrowserState* st = (BrowserState*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    if (msg == WM_KEYDOWN && wp == VK_RETURN && st) {
        PostMessage(st->hwnd, WM_SPARK_GO, 0, 0);
        return 0;
    }
    WNDPROC old = st ? st->addr_old_proc : nullptr;
    return old ? CallWindowProc(old, hwnd, msg, wp, lp)
               : DefWindowProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    BrowserState* st = (BrowserState*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            st = new BrowserState();
            st->hwnd = hwnd;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)st);

            NONCLIENTMETRICS ncm = {sizeof(ncm)};
            SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
            st->font = CreateFontIndirect(&ncm.lfMessageFont);

            int y = (kToolbarH - 24) / 2;
            st->hwnd_back = CreateWindowW(L"BUTTON", L"<", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                          kMargin, y, 34, 24, hwnd, (HMENU)IDC_NAV_BACK,
                                          GetModuleHandle(nullptr), nullptr);
            st->hwnd_fwd = CreateWindowW(L"BUTTON", L">", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                         0, y, 34, 24, hwnd, (HMENU)IDC_NAV_FWD,
                                         GetModuleHandle(nullptr), nullptr);
            st->hwnd_addr = CreateWindowW(L"EDIT", L"",
                                          WS_CHILD | WS_VISIBLE | WS_BORDER | ES_LEFT | ES_AUTOHSCROLL,
                                          0, y, 200, 24, hwnd, (HMENU)IDC_ADDR,
                                          GetModuleHandle(nullptr), nullptr);
            st->hwnd_go = CreateWindowW(L"BUTTON", L"Go", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                        0, y, 56, 24, hwnd, (HMENU)IDC_GO,
                                        GetModuleHandle(nullptr), nullptr);
            for (HWND c : {st->hwnd_back, st->hwnd_fwd, st->hwnd_addr, st->hwnd_go})
                SendMessage(c, WM_SETFONT, (WPARAM)st->font, TRUE);
            SendMessage(st->hwnd_addr, EM_SETCUEBANNER, FALSE,
                        (LPARAM)L"Type a URL and press Enter");

            SetWindowLongPtr(st->hwnd_addr, GWLP_USERDATA, (LONG_PTR)st);
            st->addr_old_proc = (WNDPROC)SetWindowLongPtr(
                st->hwnd_addr, GWLP_WNDPROC, (LONG_PTR)addr_wndproc);

            RECT rc;
            GetClientRect(hwnd, &rc);
            st->page_cx = rc.right;
            st->page_cy = rc.bottom - kToolbarH;
            layout_toolbar(st, rc.right);

            render_body(st, kStartPage);
            update_history_buttons(st);
            return 0;
        }
        case WM_SIZE: {
            if (!st) break;
            int w = LOWORD(lp), h = HIWORD(lp);
            layout_toolbar(st, w);
            st->page_cx = w;
            st->page_cy = h - kToolbarH;
            if (st->page_loaded) {
                try {
                    st->runtime.set_viewport_size(std::max(50.0, (double)w),
                                                  std::max(50.0, (double)(h - kToolbarH)));
                    st->runtime.render();
                } catch (...) {
                }
                update_scrollbar(st);
            }
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1; // we paint everything in WM_PAINT
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT client;
                GetClientRect(hwnd, &client);
                RECT bar = {0, 0, client.right, kToolbarH};
                FillRect(hdc, &bar, GetSysColorBrush(COLOR_BTNFACE));
                paint_page(st, hdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_VSCROLL: {
            if (!st) break;
            int code = LOWORD(wp);
            switch (code) {
                case SB_LINEUP: scroll_by(st, -20); break;
                case SB_LINEDOWN: scroll_by(st, 20); break;
                case SB_PAGEUP: scroll_by(st, -st->page_cy); break;
                case SB_PAGEDOWN: scroll_by(st, st->page_cy); break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: {
                    SCROLLINFO si = {sizeof(si), SIF_TRACKPOS};
                    GetScrollInfo(hwnd, SB_VERT, &si);
                    int max_pos = std::max(0, st->content_h - st->page_cy);
                    int ny = std::min(std::max(0, si.nTrackPos), max_pos);
                    if (ny != st->scroll_y) {
                        st->scroll_y = ny;
                        SetScrollPos(hwnd, SB_VERT, ny, TRUE);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                    break;
                }
                case SB_TOP: scroll_by(st, -st->scroll_y); break;
                case SB_BOTTOM:
                    scroll_by(st, std::max(0, st->content_h - st->page_cy) - st->scroll_y);
                    break;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!st) break;
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            scroll_by(st, -delta * 60 / WHEEL_DELTA);
            return 0;
        }
        case WM_SPARK_GO: {
            if (!st) break;
            try {
                navigate_new(st, get_address_text(st));
            } catch (...) {
                render_body(st, make_error_html("Couldn't load this page",
                                                "That address couldn't be used."));
            }
            return 0;
        }
        case WM_SPARK_NAV_DONE: {
            if (!st) break;
            try {
                on_nav_done(st, (int)wp, (spark::FetchResult*)lp);
            } catch (...) {
                delete (spark::FetchResult*)lp;
                render_body(st, make_error_html("Couldn't load this page",
                                                "Something went wrong showing the result."));
            }
            return 0;
        }
        case WM_SPARK_IMG_DONE: {
            if (!st) break;
            try {
                on_img_done(st, (int)wp, (ImgResult*)lp);
            } catch (...) {
                delete (ImgResult*)lp;
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!st) break;
            SetFocus(hwnd);
            int cx = GET_X_LPARAM(lp), cy = GET_Y_LPARAM(lp);
            if (cy < kToolbarH) break; // the toolbar, not the page
            // Client coords -> layout coords (y is absolute, unscrolled).
            double lx = (double)cx;
            double ly = (double)(cy - kToolbarH + st->scroll_y);
            auto hit = st->runtime.hit_test(lx, ly);
            if (hit.found && hit.kind == "text") {
                st->focused_input = hit.element;
            } else if (hit.found &&
                       (hit.kind == "submit" || hit.kind == "button")) {
                st->focused_input = nullptr;
                try {
                    submit_form(st, hit.element);
                } catch (...) {
                }
            } else {
                st->focused_input = nullptr;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CHAR: {
            if (!st || !st->focused_input) break;
            if (wp < 32 || wp == 127) break; // control chars handled in WM_KEYDOWN
            auto* el = static_cast<ignite::ElementNode*>(st->focused_input.get());
            std::string val = el->get_attribute("value");
            // Append the typed character (UTF-16 -> UTF-8).
            wchar_t wc = (wchar_t)wp;
            char utf8[4] = {0};
            int n = WideCharToMultiByte(CP_UTF8, 0, &wc, 1, utf8, sizeof(utf8),
                                        nullptr, nullptr);
            if (n > 0) val.append(utf8, n);
            try {
                st->runtime.set_input_value(st->focused_input, val);
            } catch (...) {
            }
            update_scrollbar(st);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!st) break;
            if (wp == VK_RETURN && st->focused_input) {
                try {
                    submit_form(st, st->focused_input);
                } catch (...) {
                }
                return 0;
            }
            if (wp == VK_BACK && st->focused_input) {
                auto* el = static_cast<ignite::ElementNode*>(st->focused_input.get());
                std::string val = el->get_attribute("value");
                if (!val.empty()) {
                    // Drop the last UTF-8 character.
                    size_t cut = val.size() - 1;
                    while (cut > 0 && (val[cut] & 0xC0) == 0x80) cut--;
                    val.resize(cut);
                    try {
                        st->runtime.set_input_value(st->focused_input, val);
                    } catch (...) {
                    }
                    update_scrollbar(st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_ESCAPE && st->focused_input) {
                st->focused_input = nullptr;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            switch (LOWORD(wp)) {
                case IDC_NAV_BACK: navigate_history(st, st->history_pos - 1); break;
                case IDC_NAV_FWD: navigate_history(st, st->history_pos + 1); break;
                case IDC_GO:
                    try {
                        navigate_new(st, get_address_text(st));
                    } catch (...) {
                        render_body(st, make_error_html("Couldn't load this page",
                                                        "That address couldn't be used."));
                    }
                    break;
            }
            return 0;
        }
        case WM_DESTROY: {
            delete st;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int cmd_show) {
    // GDI+ (image decoding for <img>).
    Gdiplus::GdiplusStartupInput gdiplus_input;
    ULONG_PTR gdiplus_token = 0;
    Gdiplus::GdiplusStartup(&gdiplus_token, &gdiplus_input, nullptr);

    const wchar_t* kClass = L"SparkBrowser";
    WNDCLASSW wc = {};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr; // painted manually
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, kClass, L"Spark",
                                WS_OVERLAPPEDWINDOW | WS_VSCROLL,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1024, 700,
                                nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, cmd_show);
    UpdateWindow(hwnd);

    ACCEL accels[] = {
        {FALT, VK_LEFT, IDC_NAV_BACK},
        {FALT, VK_RIGHT, IDC_NAV_FWD},
    };
    HACCEL hacc = CreateAcceleratorTable(accels, 2);

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (!TranslateAccelerator(hwnd, hacc, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    DestroyAcceleratorTable(hacc);
    if (gdiplus_token) Gdiplus::GdiplusShutdown(gdiplus_token);
    return (int)msg.wParam;
}
