// StockLens native UI: Win32 window, worker thread, watchlist and CLI.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <shellapi.h>

#include "core.h"
#include "net.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

const wchar_t kAppClass[] = L"StockLensWnd";
const wchar_t kPageClass[] = L"SLPage";
const wchar_t kChartClass[] = L"SLChart";
const wchar_t kHistClass[] = L"SLHist";
const wchar_t kKpiClass[] = L"SLKpi";
constexpr int kPageCount = 8;

enum {
    ID_RUN = 1001,
    ID_STOP,
    ID_TICKER,
    ID_TABS,
    ID_SAVE,
    ID_OVERVIEW = 1010,
    ID_MATCHES,
    ID_MATCHNOTE,
    ID_NEWS,
    ID_SOCIAL,
    ID_WL_INPUT,
    ID_WL_ADD,
    ID_WL_REMOVE,
    ID_WL_CHECK,
    ID_WL_LIST,
    ID_METHOD,
    ID_STATUS,
    ID_WL_BUYONLY,
    ID_SIG_LIST,
    ID_SIG_UPDATE,
    ID_SIG_PAPER,
    ID_SIG_REMOVE,
    ID_SIG_HINT,
    ID_PAPER_LIST,
    ID_PAPER_ADD,
    ID_PAPER_BTN_ADD,
    ID_PAPER_BTN_UPDATE,
    ID_PAPER_BTN_REMOVE,
    ID_PAPER_SUMMARY,
    ID_HIST,
    ID_THEME = 1100,
    ID_TRAY_SHOW = 2001,
    ID_TRAY_SCAN,
    ID_TRAY_CHECKNOW,
    ID_TRAY_EXIT
};

enum {
    WM_APP_PROGRESS_MSG = WM_APP + 1,
    WM_APP_DONE_MSG,
    WM_APP_ERROR_MSG,
    WM_APP_WATCHROW_MSG,
    WM_APP_WATCHDONE_MSG,
    WM_APP_STOPPED_MSG,
    WM_APP_TRAY_MSG,
    WM_APP_ALERT_MSG,
    WM_APP_SIGDONE_MSG,
    WM_APP_PAPERDONE_MSG
};

// Theme colors. The Dark mode switch changes these at run time.
COLORREF cBg = RGB(245, 247, 251);
COLORREF cCard = RGB(255, 255, 255);
COLORREF cText = RGB(23, 32, 44);
COLORREF cMuted = RGB(104, 116, 134);
COLORREF cAccent = RGB(37, 99, 235);
COLORREF cAccentDark = RGB(29, 78, 216);
COLORREF cGreen = RGB(5, 150, 105);
COLORREF cRed = RGB(220, 38, 38);
COLORREF cBorder = RGB(226, 232, 240);
COLORREF cRowAlt = RGB(248, 250, 253);
COLORREF cGrid = RGB(236, 240, 246);
COLORREF cArea = RGB(226, 238, 255);
COLORREF cBtnDown = RGB(233, 238, 246);
COLORREF cBtnOff = RGB(249, 250, 252);
COLORREF cBtnOffText = RGB(166, 174, 186);
COLORREF cPrimaryOff = RGB(157, 184, 243);
COLORREF cProgressBg = RGB(236, 240, 247);

void set_theme_colors(bool dark) {
    if (!dark) {
        cBg = RGB(245, 247, 251);
        cCard = RGB(255, 255, 255);
        cText = RGB(23, 32, 44);
        cMuted = RGB(104, 116, 134);
        cAccent = RGB(37, 99, 235);
        cAccentDark = RGB(29, 78, 216);
        cGreen = RGB(5, 150, 105);
        cRed = RGB(220, 38, 38);
        cBorder = RGB(226, 232, 240);
        cRowAlt = RGB(248, 250, 253);
        cGrid = RGB(236, 240, 246);
        cArea = RGB(226, 238, 255);
        cBtnDown = RGB(233, 238, 246);
        cBtnOff = RGB(249, 250, 252);
        cBtnOffText = RGB(166, 174, 186);
        cPrimaryOff = RGB(157, 184, 243);
        cProgressBg = RGB(236, 240, 247);
    } else {
        cBg = RGB(13, 17, 23);
        cCard = RGB(22, 27, 34);
        cText = RGB(230, 237, 243);
        cMuted = RGB(139, 148, 158);
        cAccent = RGB(47, 129, 247);
        cAccentDark = RGB(31, 111, 235);
        cGreen = RGB(63, 185, 127);
        cRed = RGB(248, 81, 73);
        cBorder = RGB(48, 54, 61);
        cRowAlt = RGB(28, 34, 43);
        cGrid = RGB(44, 51, 61);
        cArea = RGB(28, 55, 92);
        cBtnDown = RGB(38, 46, 58);
        cBtnOff = RGB(28, 34, 43);
        cBtnOffText = RGB(86, 96, 110);
        cPrimaryOff = RGB(45, 76, 132);
        cProgressBg = RGB(38, 46, 58);
    }
}

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr;
UINT g_dpi = 96;
bool g_busy = false;
bool g_close_pending = false;
bool g_rich = false;
bool g_dark = false;

HBRUSH gBgBrush = nullptr, gCardBrush = nullptr, gBorderBrush = nullptr, gAccentBrush = nullptr;
std::vector<HBRUSH> g_retired_brushes;

// Old brushes stay alive because window classes keep their background handle.
void recreate_brushes() {
    if (gBgBrush) g_retired_brushes.push_back(gBgBrush);
    if (gCardBrush) g_retired_brushes.push_back(gCardBrush);
    if (gBorderBrush) g_retired_brushes.push_back(gBorderBrush);
    if (gAccentBrush) g_retired_brushes.push_back(gAccentBrush);
    gBgBrush = CreateSolidBrush(cBg);
    gCardBrush = CreateSolidBrush(cCard);
    gBorderBrush = CreateSolidBrush(cBorder);
    gAccentBrush = CreateSolidBrush(cAccent);
}

HFONT gFont = nullptr, gFontBold = nullptr, gFontTitle = nullptr, gFontSub = nullptr,
      gFontSmall = nullptr, gFontKpi = nullptr;

HWND g_title = nullptr, g_subtitle = nullptr, g_save = nullptr, g_theme = nullptr;
HWND g_ticker_label = nullptr, g_ticker = nullptr, g_analyze = nullptr, g_stop = nullptr;
HWND g_status = nullptr, g_progress = nullptr, g_tabs = nullptr, g_footer = nullptr;
HWND g_pages[kPageCount] = {};
HWND g_kpi_hwnd = nullptr, g_chart = nullptr, g_overview = nullptr;
HWND g_hist_chart = nullptr, g_paper_add = nullptr;
HWND g_matches = nullptr, g_matches_note = nullptr, g_news = nullptr, g_social = nullptr;
HWND g_wl_input = nullptr, g_wl_add = nullptr, g_wl_remove = nullptr, g_wl_check = nullptr,
     g_wl_list = nullptr, g_wl_hint = nullptr, g_wl_buyonly = nullptr;
HWND g_signals = nullptr, g_sig_update = nullptr, g_sig_paper = nullptr, g_sig_remove = nullptr,
     g_sig_hint = nullptr;
HWND g_paper_list = nullptr, g_paper_btn_add = nullptr, g_paper_btn_update = nullptr,
     g_paper_btn_remove = nullptr, g_paper_summary = nullptr;
HWND g_method = nullptr;

sl::Result g_result;
sl::CollectResult g_collect;
std::string g_report;
bool g_have_result = false;
std::vector<sl::Headline> g_news_list;
std::vector<std::string> g_social_urls;
std::vector<sl::PriceDay> g_chart_prices;
std::vector<std::string> g_chart_marks;
COLORREF g_status_color = cMuted;

// Tray, silent scan and settings state.
std::string g_alert_ticker;
bool g_quit = false;
bool g_hint_shown = false;
std::atomic<bool> g_hidden{false};
std::atomic<bool> g_scan_on{true};
std::atomic<bool> g_scan_exit{false};
std::atomic<bool> g_scan_now{false};
std::atomic<bool> g_job_running{false};
HANDLE g_scan_wake = nullptr;
std::mutex g_scan_mu;
std::vector<std::string> g_scan_tickers;
NOTIFYICONDATAW g_nid{};
bool g_tray_added = false;
UINT g_taskbar_msg = 0;
std::thread g_scanner;

struct KpiCard {
    std::wstring label;
    std::wstring value;
    std::wstring sub;
    COLORREF color;
};
KpiCard g_kpi[4] = {{L"PRICE", L"-", L"", cText},
                    {L"TODAY", L"-", L"", cMuted},
                    {L"20 DAYS", L"-", L"", cMuted},
                    {L"VERDICT", L"Not checked", L"Press Analyze", cMuted}};

struct WatchRow {
    std::string ticker;
    std::string label;
    std::string confidence;
    std::string state = "not checked";
    double price = 0.0;
    std::optional<double> change_1d;
    std::optional<double> change_20d;
    std::string sector;
    std::optional<double> sector_change_20d;
    double model_p = 0.0;
    bool has_model = false;
    std::string note;
};
std::vector<WatchRow> g_watch;
std::vector<size_t> g_wl_view;         // list row -> index in g_watch
int g_wl_sort_col = -1;                // -1 means the order tickers were added
bool g_wl_sort_desc = true;
bool g_wl_filter_buy = false;
std::vector<sl::SignalLogEntry> g_signals_data;
std::vector<size_t> g_sig_view;        // list row -> index in g_signals_data
std::vector<sl::PaperPosition> g_paper;
std::mutex g_store_mu;                 // guards signals.csv and paper.csv

struct DonePayload {
    sl::CollectResult collect;
    sl::Result result;
    std::string report;
    double seconds = 0.0;
};

struct WatchPayload {
    WatchRow row;
};

struct AlertPayload {
    std::string ticker;
    std::string title;
    std::string detail;
    std::string state;
};

struct PaperDonePayload {
    std::vector<sl::PaperPosition> positions;
    std::string message;
    bool ok = false;
};

int S(int px) { return MulDiv(px, (int)g_dpi, 96); }

std::wstring wstr(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string nstr(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring edit_text(const std::string& s) {
    std::wstring w = wstr(s);
    std::wstring out;
    out.reserve(w.size() + 256);
    for (wchar_t c : w) {
        if (c == L'\n')
            out += L"\r\n";
        else
            out.push_back(c);
    }
    return out;
}

std::string safe_ticker(const std::string& t) {
    std::string out;
    for (char c : t) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '.' || c == '-' || c == '_')
            out.push_back(c);
        else
            out.push_back('_');
    }
    if (out.empty()) out = "ticker";
    return out;
}

bool valid_ticker(const std::string& t) {
    if (t.empty() || t.size() > 12) return false;
    for (char c : t) {
        unsigned char u = (unsigned char)c;
        if (!(std::isalnum(u) || c == '.' || c == '-' || c == '^' || c == '=')) return false;
    }
    return true;
}

bool is_rich_control(HWND h) {
    if (!h) return false;
    wchar_t cls[32] = {};
    GetClassNameW(h, cls, 31);
    return _wcsicmp(cls, L"RICHEDIT50W") == 0;
}

COLORREF change_color(const std::optional<double>& v) {
    if (!v) return cMuted;
    if (*v > 0.0) return cGreen;
    if (*v < 0.0) return cRed;
    return cMuted;
}

COLORREF verdict_color(const std::string& label) {
    if (label == "Buy" || label == "Leans up") return cGreen;
    if (label == "Leans down" || label == "Sell") return cRed;
    return cMuted;
}

void set_status(const std::string& s, COLORREF color = cMuted) {
    g_status_color = color;
    if (g_status) SetWindowTextW(g_status, wstr(s).c_str());
    if (g_status) InvalidateRect(g_status, nullptr, TRUE);
}

std::string ticker_text() {
    wchar_t buf[64] = {};
    GetWindowTextW(g_ticker, buf, 63);
    return sl::to_upper(sl::trim(nstr(buf)));
}

std::string stats_line(const sl::Stats* s) {
    if (!s) return "no data";
    return "median " + sl::fmt_signed(s->median, 2) + "% | up " + sl::fmt_fixed(s->win * 100.0, 0) +
           "% of the time | middle half " + sl::fmt_signed(s->p25, 2) + "% to " +
           sl::fmt_signed(s->p75, 2) + "% | worst " + sl::fmt_signed(s->worst, 2) + "% | best " +
           sl::fmt_signed(s->best, 2) + "%";
}

std::wstring win_text(HWND h) {
    int n = GetWindowTextLengthW(h);
    if (n <= 0) return std::wstring();
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}

bool is_header_line(const std::wstring& line) {
    int letters = 0;
    for (wchar_t c : line) {
        if (std::iswalpha((wint_t)c)) {
            if (std::iswlower((wint_t)c)) return false;
            ++letters;
        }
    }
    return letters >= 3;
}

void apply_rich_format(HWND h, long start, long end, COLORREF color, int points, bool bold) {
    if (end <= start) return;
    SendMessageW(h, EM_SETSEL, (WPARAM)start, (LPARAM)end);
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_SIZE | CFM_BOLD | CFM_FACE;
    cf.crTextColor = color;
    cf.yHeight = points * 20;
    cf.dwEffects = bold ? CFE_BOLD : 0;
    wcscpy(cf.szFaceName, L"Segoe UI");
    SendMessageW(h, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

void set_rich_text(HWND h, const std::string& text, bool overview) {
    if (!h) return;
    const std::wstring body = edit_text(text);
    SetWindowTextW(h, body.c_str());
    if (!is_rich_control(h)) return;

    CHARFORMAT2W base{};
    base.cbSize = sizeof(base);
    base.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD;
    base.yHeight = 10 * 20;
    base.crTextColor = cText;
    base.dwEffects = 0;
    wcscpy(base.szFaceName, L"Segoe UI");
    SendMessageW(h, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&base);

    const std::wstring buf = win_text(h);
    size_t pos = 0;
    bool after_verdict = false;
    bool first_line = overview;
    while (pos < buf.size()) {
        size_t end = buf.find_first_of(L"\r\n", pos);
        if (end == std::wstring::npos) end = buf.size();
        std::wstring line = buf.substr(pos, end - pos);
        std::wstring trimmed;
        for (wchar_t c : line) {
            if (!std::iswspace((wint_t)c)) trimmed.push_back(c);
        }
        if (!trimmed.empty() && first_line) {
            apply_rich_format(h, (long)pos, (long)end, cMuted, 9, false);
            first_line = false;
        } else if (!trimmed.empty() && is_header_line(trimmed)) {
            apply_rich_format(h, (long)pos, (long)end, cAccent, 11, true);
            after_verdict = overview && trimmed == L"VERDICT";
        } else if (overview && after_verdict && !trimmed.empty()) {
            apply_rich_format(h, (long)pos, (long)end, verdict_color(g_result.label), 13, true);
            after_verdict = false;
        }
        pos = end;
        while (pos < buf.size() && (buf[pos] == L'\r' || buf[pos] == L'\n')) ++pos;
    }
    SendMessageW(h, EM_SETSEL, 0, 0);
    SendMessageW(h, EM_HIDESELECTION, TRUE, TRUE);
    InvalidateRect(h, nullptr, TRUE);
}

void draw_theme_toggle(const DRAWITEMSTRUCT* d) {
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    const bool pressed = (d->itemState & ODS_SELECTED) != 0;
    HBRUSH brush = CreateSolidBrush(pressed ? cBtnDown : cCard);
    HPEN pen = CreatePen(PS_SOLID, 1, cBorder);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(8), S(8));
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(brush);
    DeleteObject(pen);

    wchar_t label[64] = {};
    GetWindowTextW(d->hwndItem, label, 63);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, cText);
    HGDIOBJ old_font = SelectObject(dc, gFont);
    RECT tr{r.left + S(12), r.top, r.right - S(42), r.bottom};
    DrawTextW(dc, label, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const bool on = g_dark;
    const int mid = (r.top + r.bottom) / 2;
    RECT track{r.right - S(40), mid - S(9), r.right - S(8), mid + S(9)};
    HBRUSH tb = CreateSolidBrush(on ? cAccent : cBorder);
    HPEN tp = CreatePen(PS_SOLID, 1, on ? cAccent : cBorder);
    HGDIOBJ ob = SelectObject(dc, tb);
    HGDIOBJ op = SelectObject(dc, tp);
    RoundRect(dc, track.left, track.top, track.right, track.bottom, S(18), S(18));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(tb);
    DeleteObject(tp);

    const int cx = on ? track.right - S(9) : track.left + S(9);
    HBRUSH knob = CreateSolidBrush(RGB(255, 255, 255));
    HGDIOBJ kb = SelectObject(dc, knob);
    HGDIOBJ kp = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, cx - S(6), mid - S(6), cx + S(6), mid + S(6));
    SelectObject(dc, kb);
    SelectObject(dc, kp);
    DeleteObject(knob);
    SelectObject(dc, old_font);
    if (d->itemState & ODS_FOCUS) {
        RECT focus{r.left + S(4), r.top + S(4), r.right - S(4), r.bottom - S(4)};
        DrawFocusRect(dc, &focus);
    }
}

void draw_check_toggle(const DRAWITEMSTRUCT* d) {
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    FillRect(dc, &r, gBgBrush);
    const int box = S(14);
    const int bx = r.left + S(2), by = r.top + (r.bottom - r.top - box) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, g_wl_filter_buy ? cAccent : cBorder);
    HBRUSH brush = CreateSolidBrush(g_wl_filter_buy ? cAccent : cCard);
    HGDIOBJ ob = SelectObject(dc, brush);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, bx, by, bx + box, by + box, S(4), S(4));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(brush);
    DeleteObject(pen);
    if (g_wl_filter_buy) {
        HPEN check = CreatePen(PS_SOLID, S(2), RGB(255, 255, 255));
        HGDIOBJ oc = SelectObject(dc, check);
        MoveToEx(dc, bx + S(3), by + S(7), nullptr);
        LineTo(dc, bx + S(6), by + S(10));
        LineTo(dc, bx + S(11), by + S(4));
        SelectObject(dc, oc);
        DeleteObject(check);
    }
    wchar_t label[96] = {};
    GetWindowTextW(d->hwndItem, label, 95);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, cText);
    HGDIOBJ old_font = SelectObject(dc, gFont);
    RECT tr{bx + box + S(6), r.top, r.right, r.bottom};
    DrawTextW(dc, label, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old_font);
    if (d->itemState & ODS_FOCUS) {
        RECT focus{r.left + S(2), r.top + S(2), r.right - S(2), r.bottom - S(2)};
        DrawFocusRect(dc, &focus);
    }
}

void draw_button(const DRAWITEMSTRUCT* d) {
    if (!d) return;
    if (d->CtlID == ID_THEME) {
        draw_theme_toggle(d);
        return;
    }
    if (d->CtlID == ID_WL_BUYONLY) {
        draw_check_toggle(d);
        return;
    }
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    const bool primary = (d->CtlID == ID_RUN || d->CtlID == ID_WL_CHECK);
    const bool disabled = (d->itemState & ODS_DISABLED) != 0;
    const bool pressed = (d->itemState & ODS_SELECTED) != 0;

    COLORREF fill;
    COLORREF text;
    COLORREF border;
    if (primary) {
        fill = disabled ? cPrimaryOff : (pressed ? cAccentDark : cAccent);
        text = RGB(255, 255, 255);
        border = fill;
    } else {
        fill = disabled ? cBtnOff : (pressed ? cBtnDown : cCard);
        text = disabled ? cBtnOffText : cText;
        border = cBorder;
    }

    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(8), S(8));
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(brush);
    DeleteObject(pen);

    wchar_t label[96] = {};
    GetWindowTextW(d->hwndItem, label, 95);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text);
    HGDIOBJ old_font = SelectObject(dc, gFontBold);
    RECT text_rc = r;
    DrawTextW(dc, label, -1, &text_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old_font);
    if (d->itemState & ODS_FOCUS) {
        RECT focus{r.left + S(4), r.top + S(4), r.right - S(4), r.bottom - S(4)};
        DrawFocusRect(dc, &focus);
    }
}

void draw_tab(const DRAWITEMSTRUCT* d) {
    if (!d) return;
    const bool selected = (int)d->itemID == TabCtrl_GetCurSel(g_tabs);
    FillRect(d->hDC, &d->rcItem, selected ? gCardBrush : gBgBrush);
    wchar_t label[96] = {};
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = label;
    item.cchTextMax = 95;
    TabCtrl_GetItem(g_tabs, d->itemID, &item);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, selected ? cText : cMuted);
    HGDIOBJ old_font = SelectObject(d->hDC, selected ? gFontBold : gFont);
    RECT text_rc = d->rcItem;
    DrawTextW(d->hDC, label, -1, &text_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(d->hDC, old_font);
    if (selected) {
        RECT bar{d->rcItem.left + S(14), d->rcItem.bottom - S(3),
                 d->rcItem.right - S(14), d->rcItem.bottom};
        FillRect(d->hDC, &bar, gAccentBrush);
    }
}

void paint_header(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(dc, &rc, gBgBrush);
    RECT head{0, 0, rc.right, S(104)};
    FillRect(dc, &head, gCardBrush);
    RECT line{0, S(103), rc.right, S(104)};
    FillRect(dc, &line, gBorderBrush);
    RECT foot_line{0, rc.bottom - S(30), rc.right, rc.bottom - S(29)};
    FillRect(dc, &foot_line, gBorderBrush);

    HBRUSH accent = CreateSolidBrush(cAccent);
    HPEN pen = CreatePen(PS_SOLID, 1, cAccent);
    HGDIOBJ ob = SelectObject(dc, accent);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, S(16), S(14), S(46), S(44), S(9), S(9));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(accent);
    DeleteObject(pen);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HGDIOBJ old = SelectObject(dc, gFontKpi);
    RECT logo{S(16), S(13), S(46), S(44)};
    DrawTextW(dc, L"S", -1, &logo, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
    EndPaint(hwnd, &ps);
}

void paint_kpi(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, gBgBrush);
    SetBkMode(mem, TRANSPARENT);

    const int gap = S(10);
    const int card_w = (W - gap * 3) / 4;
    const int card_h = H - S(4);
    for (int i = 0; i < 4; ++i) {
        RECT card{i * (card_w + gap), 0, i * (card_w + gap) + card_w, card_h};
        HBRUSH brush = CreateSolidBrush(cCard);
        HPEN pen = CreatePen(PS_SOLID, 1, cBorder);
        HGDIOBJ ob = SelectObject(mem, brush);
        HGDIOBJ op = SelectObject(mem, pen);
        RoundRect(mem, card.left, card.top, card.right, card.bottom, S(10), S(10));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(brush);
        DeleteObject(pen);

        SetTextColor(mem, cMuted);
        HGDIOBJ old = SelectObject(mem, gFontSmall);
        RECT lr{card.left + S(14), card.top + S(9), card.right - S(10), card.top + S(25)};
        DrawTextW(mem, g_kpi[i].label.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE);
        SelectObject(mem, gFontKpi);
        SetTextColor(mem, g_kpi[i].color);
        RECT vr{card.left + S(14), card.top + S(27), card.right - S(10), card.top + S(55)};
        DrawTextW(mem, g_kpi[i].value.c_str(), -1, &vr,
                  DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!g_kpi[i].sub.empty()) {
            SelectObject(mem, gFontSmall);
            SetTextColor(mem, cMuted);
            RECT sr{card.left + S(14), card.top + S(58), card.right - S(10), card.top + S(74)};
            DrawTextW(mem, g_kpi[i].sub.c_str(), -1, &sr,
                      DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        SelectObject(mem, old);
    }

    BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void paint_chart(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, gBgBrush);
    if (W > 8 && H > 8) {
        HBRUSH brush = CreateSolidBrush(cCard);
        HPEN pen = CreatePen(PS_SOLID, 1, cBorder);
        HGDIOBJ ob = SelectObject(mem, brush);
        HGDIOBJ op = SelectObject(mem, pen);
        RoundRect(mem, 0, 0, W, H, S(12), S(12));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(brush);
        DeleteObject(pen);
    }
    SetBkMode(mem, TRANSPARENT);

    SetTextColor(mem, cText);
    HGDIOBJ old_font = SelectObject(mem, gFontBold);
    RECT title{S(16), S(10), W - S(16), S(28)};
    DrawTextW(mem, L"12-month close", -1, &title, DT_LEFT | DT_SINGLELINE);

    const int left = S(16), right = W - S(16), top = S(36), bottom = H - S(28);
    if (g_chart_prices.size() < 2 || right - left < S(30) || bottom - top < S(30)) {
        RECT msg{left, top, right, bottom};
        SelectObject(mem, gFont);
        SetTextColor(mem, cMuted);
        DrawTextW(mem, L"Run a check to see the chart.", -1, &msg,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        SelectObject(mem, gFontSmall);
        SetTextColor(mem, cMuted);
        SIZE legend_size{};
        GetTextExtentPoint32W(mem, L"matched day", 11, &legend_size);
        RECT legend{right - legend_size.cx, S(12), right, S(26)};
        DrawTextW(mem, L"matched day", -1, &legend, DT_RIGHT | DT_SINGLELINE);
        HBRUSH legend_dot = CreateSolidBrush(cRed);
        HGDIOBJ ob = SelectObject(mem, legend_dot);
        HGDIOBJ op = SelectObject(mem, GetStockObject(NULL_PEN));
        Ellipse(mem, right - legend_size.cx - S(12), S(16), right - legend_size.cx - S(4), S(24));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(legend_dot);

        double lo = g_chart_prices[0].close, hi = lo;
        for (const auto& p : g_chart_prices) {
            lo = std::min(lo, p.close);
            hi = std::max(hi, p.close);
        }
        if (hi - lo < 1e-9) {
            hi += 1.0;
            lo -= 1.0;
        }
        const int n = (int)g_chart_prices.size();
        std::vector<POINT> pts;
        pts.reserve((size_t)n);
        for (int i = 0; i < n; ++i) {
            POINT pt{};
            pt.x = left + (int)((long long)(right - left) * i / (n - 1));
            pt.y = bottom - (int)((g_chart_prices[(size_t)i].close - lo) / (hi - lo) *
                                  (bottom - top));
            pts.push_back(pt);
        }

        HPEN grid_pen = CreatePen(PS_SOLID, 1, cGrid);
        HGDIOBJ old_pen = SelectObject(mem, grid_pen);
        for (int k = 1; k <= 3; ++k) {
            int y = top + (bottom - top) * k / 4;
            MoveToEx(mem, left, y, nullptr);
            LineTo(mem, right, y);
        }
        SelectObject(mem, old_pen);
        DeleteObject(grid_pen);

        std::vector<POINT> area = pts;
        area.push_back(POINT{right, bottom});
        area.push_back(POINT{left, bottom});
        HBRUSH fill = CreateSolidBrush(cArea);
        HGDIOBJ old_fill_brush = SelectObject(mem, fill);
        HGDIOBJ old_fill_pen = SelectObject(mem, GetStockObject(NULL_PEN));
        Polygon(mem, area.data(), (int)area.size());
        SelectObject(mem, old_fill_brush);
        SelectObject(mem, old_fill_pen);
        DeleteObject(fill);

        HPEN line_pen = CreatePen(PS_SOLID, S(2), cAccent);
        HGDIOBJ old_line_pen = SelectObject(mem, line_pen);
        Polyline(mem, pts.data(), n);
        SelectObject(mem, old_line_pen);
        DeleteObject(line_pen);

        HBRUSH dot = CreateSolidBrush(cRed);
        HBRUSH ring = CreateSolidBrush(cCard);
        for (const auto& mark : g_chart_marks) {
            for (int i = 0; i < n; ++i) {
                if (g_chart_prices[(size_t)i].date == mark) {
                    const int x = pts[(size_t)i].x, y = pts[(size_t)i].y;
                    HGDIOBJ ob = SelectObject(mem, ring);
                    HGDIOBJ op = SelectObject(mem, GetStockObject(NULL_PEN));
                    Ellipse(mem, x - S(6), y - S(6), x + S(6), y + S(6));
                    SelectObject(mem, dot);
                    Ellipse(mem, x - S(4), y - S(4), x + S(4), y + S(4));
                    SelectObject(mem, ob);
                    SelectObject(mem, op);
                    break;
                }
            }
        }
        DeleteObject(dot);
        DeleteObject(ring);

        SelectObject(mem, gFontSmall);
        SetTextColor(mem, cMuted);
        std::wstring labels =
            L"low " + wstr(sl::fmt_fixed(lo, 2)) + L"    high " + wstr(sl::fmt_fixed(hi, 2));
        TextOutW(mem, left, bottom + S(5), labels.c_str(), (int)labels.size());
    }
    SelectObject(mem, old_font);

    BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void paint_hist(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, gBgBrush);
    if (W > 8 && H > 8) {
        HBRUSH brush = CreateSolidBrush(cCard);
        HPEN pen = CreatePen(PS_SOLID, 1, cBorder);
        HGDIOBJ ob = SelectObject(mem, brush);
        HGDIOBJ op = SelectObject(mem, pen);
        RoundRect(mem, 0, 0, W, H, S(12), S(12));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(brush);
        DeleteObject(pen);
    }
    SetBkMode(mem, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(mem, gFontBold);
    SetTextColor(mem, cText);
    RECT title{S(16), S(9), W - S(250), S(27)};
    DrawTextW(mem, L"Verdict history - last 60 trading days", -1, &title,
              DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    const auto& hist = g_result.verdict_history;
    if (!g_have_result || hist.size() < 2) {
        RECT msg{S(16), S(32), W - S(16), H - S(8)};
        SelectObject(mem, gFont);
        SetTextColor(mem, cMuted);
        DrawTextW(mem, L"Run a check to see how the trained verdict changed.", -1, &msg,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, old_font);
        BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return;
    }

    const sl::VerdictPoint& lastp = hist.back();
    SelectObject(mem, gFontBold);
    SetTextColor(mem, verdict_color(lastp.label));
    const std::wstring now_line =
        L"now " + wstr(sl::fmt_fixed(lastp.p * 100.0, 1)) + L"% - " + wstr(lastp.label);
    RECT nowrc{S(240), S(9), W - S(16), S(27)};
    DrawTextW(mem, now_line.c_str(), -1, &nowrc, DT_RIGHT | DT_SINGLELINE | DT_END_ELLIPSIS);

    const double upcut = sl::model_up_cut(), buycut = sl::model_buy_cut();
    const int left = S(16), right = W - S(16), top = S(32), bottom = H - S(20);
    double lo = 1.0, hi = 0.0;
    for (const auto& v : hist) {
        lo = std::min(lo, v.p);
        hi = std::max(hi, v.p);
    }
    lo = std::min(lo, upcut);
    hi = std::max(hi, buycut);
    double pad = (hi - lo) * 0.12;
    if (pad < 0.004) pad = 0.004;
    lo -= pad;
    hi += pad;
    auto yof = [&](double p) {
        const double t = (p - lo) / (hi - lo);
        return bottom - (int)(t * (double)(bottom - top));
    };

    if (right - left > S(40) && bottom - top > S(20)) {
        HPEN grid_pen = CreatePen(PS_SOLID, 1, cGrid);
        HGDIOBJ old_pen = SelectObject(mem, grid_pen);
        for (int k = 1; k <= 3; ++k) {
            const int y = top + (bottom - top) * k / 4;
            MoveToEx(mem, left, y, nullptr);
            LineTo(mem, right, y);
        }
        SelectObject(mem, old_pen);
        DeleteObject(grid_pen);

        auto draw_cut = [&](double p, COLORREF col, const std::string& text, bool above) {
            const int y = yof(p);
            if (y < top - S(2) || y > bottom + S(2)) return;
            HPEN pen = CreatePen(PS_SOLID, 1, col);
            HGDIOBJ op = SelectObject(mem, pen);
            MoveToEx(mem, left, y, nullptr);
            LineTo(mem, right, y);
            SelectObject(mem, op);
            DeleteObject(pen);
            SelectObject(mem, gFontSmall);
            SetTextColor(mem, col);
            int ty = above ? y - S(14) : y + S(2);
            if (ty < S(28)) ty = y + S(2);
            if (ty > H - S(32)) ty = y - S(14);
            RECT tr{left + S(4), ty, left + S(210), ty + S(14)};
            DrawTextW(mem, wstr(text).c_str(), -1, &tr, DT_LEFT | DT_SINGLELINE);
        };
        draw_cut(upcut, cMuted,
                 "Leans up cut " + sl::fmt_fixed(upcut * 100.0, 1) + "%", true);
        draw_cut(buycut, cGreen,
                 "Buy cut " + sl::fmt_fixed(buycut * 100.0, 1) + "%", false);

        const int n = (int)hist.size();
        std::vector<POINT> pts;
        pts.reserve((size_t)n);
        for (int i = 0; i < n; ++i) {
            POINT pt{};
            pt.x = left + (int)((long long)(right - left) * i / (n - 1));
            pt.y = yof(hist[(size_t)i].p);
            pts.push_back(pt);
        }
        HPEN line_pen = CreatePen(PS_SOLID, S(2), cAccent);
        HGDIOBJ old_line_pen = SelectObject(mem, line_pen);
        Polyline(mem, pts.data(), n);
        SelectObject(mem, old_line_pen);
        DeleteObject(line_pen);

        HBRUSH dot = CreateSolidBrush(verdict_color(lastp.label));
        HGDIOBJ ob = SelectObject(mem, dot);
        HGDIOBJ op = SelectObject(mem, GetStockObject(NULL_PEN));
        const int lx = pts.back().x, ly = pts.back().y;
        Ellipse(mem, lx - S(4), ly - S(4), lx + S(4), ly + S(4));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(dot);

        SelectObject(mem, gFontSmall);
        SetTextColor(mem, cMuted);
        TextOutW(mem, left, H - S(18), wstr(hist.front().date).c_str(),
                 (int)hist.front().date.size());
        RECT dr{right - S(110), H - S(18), right, H - S(2)};
        DrawTextW(mem, wstr(hist.back().date).c_str(), -1, &dr, DT_RIGHT | DT_SINGLELINE);
    }

    SelectObject(mem, old_font);
    BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void set_busy(bool busy) {
    g_busy = busy;
    g_job_running.store(busy);
    EnableWindow(g_analyze, !busy);
    EnableWindow(g_ticker, !busy);
    EnableWindow(g_stop, busy);
    EnableWindow(g_save, !busy && g_have_result);
    EnableWindow(g_wl_add, !busy);
    EnableWindow(g_wl_remove, !busy);
    EnableWindow(g_wl_check, !busy);
    if (g_wl_buyonly) EnableWindow(g_wl_buyonly, !busy);
    if (g_paper_add) EnableWindow(g_paper_add, !busy && g_have_result);
    if (g_paper_btn_add) EnableWindow(g_paper_btn_add, !busy && g_have_result);
    if (g_paper_btn_update) EnableWindow(g_paper_btn_update, !busy);
    if (g_paper_btn_remove) EnableWindow(g_paper_btn_remove, !busy);
    if (g_sig_update) EnableWindow(g_sig_update, !busy);
    if (g_sig_paper) EnableWindow(g_sig_paper, !busy);
    if (g_sig_remove) EnableWindow(g_sig_remove, !busy);
    if (busy) {
        SendMessageW(g_progress, PBM_SETMARQUEE, TRUE, 40);
    } else {
        SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
        SendMessageW(g_progress, PBM_SETPOS, 0, 0);
    }
}

void lv_add(HWND lv, const std::vector<std::wstring>& cells) {
    if (cells.empty()) return;
    int idx = ListView_GetItemCount(lv);
    LVITEMW item{};
    item.mask = LVIF_TEXT;
    item.iItem = idx;
    item.pszText = const_cast<wchar_t*>(cells[0].c_str());
    int row = ListView_InsertItem(lv, &item);
    for (size_t i = 1; i < cells.size(); ++i)
        ListView_SetItemText(lv, row, (int)i, const_cast<wchar_t*>(cells[i].c_str()));
}

void setup_list(HWND lv, const std::vector<std::wstring>& names, const std::vector<int>& widths) {
    ListView_SetExtendedListViewStyle(
        lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES | LVS_EX_LABELTIP);
    ListView_SetBkColor(lv, cCard);
    ListView_SetTextBkColor(lv, cCard);
    ListView_SetTextColor(lv, cText);
    for (size_t i = 0; i < names.size() && i < widths.size(); ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = const_cast<wchar_t*>(names[i].c_str());
        col.cx = S(widths[i]);
        col.iSubItem = (int)i;
        ListView_InsertColumn(lv, (int)i, &col);
    }
}

// Owner-drawn list header so it follows the theme.
LRESULT CALLBACK HeaderProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, gCardBrush);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, cMuted);
        HGDIOBJ old = SelectObject(dc, gFontSmall);
        const int n = Header_GetItemCount(hwnd);
        for (int i = 0; i < n; ++i) {
            RECT r{};
            if (!Header_GetItemRect(hwnd, i, &r)) continue;
            wchar_t buf[128] = {};
            HDITEMW item{};
            item.mask = HDI_TEXT;
            item.pszText = buf;
            item.cchTextMax = 127;
            Header_GetItem(hwnd, i, &item);
            RECT tr = r;
            tr.left += S(8);
            tr.right -= S(4);
            DrawTextW(dc, buf, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            RECT sep{r.right - 1, r.top + S(6), r.right, r.bottom - S(6)};
            FillRect(dc, &sep, gBorderBrush);
        }
        RECT bottom{0, rc.bottom - 1, rc.right, rc.bottom};
        FillRect(dc, &bottom, gBorderBrush);
        SelectObject(dc, old);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void style_header(HWND lv) {
    if (!lv) return;
    HWND hdr = ListView_GetHeader(lv);
    if (hdr) SetWindowSubclass(hdr, HeaderProc, 5, 0);
}

void open_url(const std::string& url) {
    if (!sl::starts_with(url, "http://") && !sl::starts_with(url, "https://")) return;
    ShellExecuteW(nullptr, L"open", wstr(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------------------
// Local data files: signals.csv and paper.csv in %LOCALAPPDATA%\StockLens
// ---------------------------------------------------------------------------

std::string app_data_dir() {
    const char* base = std::getenv("LOCALAPPDATA");
    if (!base || !*base) base = std::getenv("TEMP");
    std::string dir = (base && *base) ? std::string(base) : std::string(".");
    dir += "\\StockLens";
    CreateDirectoryW(wstr(dir).c_str(), nullptr);
    return dir;
}

std::string app_data_file(const char* name) {
    return app_data_dir() + "\\" + name;
}

std::string read_file_text(const std::string& path) {
    FILE* f = _wfopen(wstr(path).c_str(), L"rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return out;
}

bool write_file_atomic(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    FILE* f = _wfopen(wstr(tmp).c_str(), L"wb");
    if (!f) return false;
    const size_t wrote = fwrite(data.data(), 1, data.size(), f);
    const bool flush_ok = fflush(f) == 0;
    fclose(f);
    if (wrote != data.size() || !flush_ok) {
        _wremove(wstr(tmp).c_str());
        return false;
    }
    if (!MoveFileExW(wstr(tmp).c_str(), wstr(path).c_str(), MOVEFILE_REPLACE_EXISTING)) {
        _wremove(wstr(path).c_str());
        if (!MoveFileExW(wstr(tmp).c_str(), wstr(path).c_str(), MOVEFILE_REPLACE_EXISTING)) {
            _wremove(wstr(tmp).c_str());
            return false;
        }
    }
    return true;
}

std::vector<sl::SignalLogEntry> load_signals_locked() {
    return sl::signals_from_csv(read_file_text(app_data_file("signals.csv")));
}

std::vector<sl::SignalLogEntry> load_signals() {
    std::lock_guard<std::mutex> lock(g_store_mu);
    return load_signals_locked();
}

bool save_signals(const std::vector<sl::SignalLogEntry>& entries) {
    std::lock_guard<std::mutex> lock(g_store_mu);
    return write_file_atomic(app_data_file("signals.csv"), sl::signals_to_csv(entries));
}

bool append_signal_entry(sl::SignalLogEntry e) {
    std::lock_guard<std::mutex> lock(g_store_mu);
    std::vector<sl::SignalLogEntry> entries = load_signals_locked();
    for (const auto& x : entries) {
        if (x.ticker == e.ticker && x.date == e.date) return false;  // one row per ticker and day
    }
    entries.push_back(std::move(e));
    return write_file_atomic(app_data_file("signals.csv"), sl::signals_to_csv(entries));
}

std::vector<sl::PaperPosition> load_paper() {
    return sl::paper_from_csv(read_file_text(app_data_file("paper.csv")));
}

bool save_paper() {
    return write_file_atomic(app_data_file("paper.csv"), sl::paper_to_csv(g_paper));
}

std::optional<double> close_on_or_before(const std::vector<sl::PriceDay>& prices,
                                         const std::string& date) {
    double found = 0.0;
    bool has = false;
    for (const auto& p : prices) {
        if (p.date <= date) {
            if (p.close > 0.0) {
                found = p.close;
                has = true;
            }
        } else {
            break;
        }
    }
    return has ? std::optional<double>(found) : std::nullopt;
}

std::string signal_edge_text(const sl::SignalLogEntry& e) {
    if (!e.result_5d || !e.spy_5d) return "-";
    return sl::fmt_signed(*e.result_5d - *e.spy_5d, 2) + " pts";
}

void refresh_signals() {
    g_signals_data = load_signals();
    g_sig_view.clear();
    for (size_t i = 0; i < g_signals_data.size(); ++i) g_sig_view.push_back(i);
    std::stable_sort(g_sig_view.begin(), g_sig_view.end(), [](size_t a, size_t b) {
        const auto& x = g_signals_data[a];
        const auto& y = g_signals_data[b];
        if (x.unix != y.unix) return x.unix > y.unix;
        if (x.date != y.date) return x.date > y.date;
        return x.ticker < y.ticker;
    });
    if (!g_signals) return;
    ListView_DeleteAllItems(g_signals);
    if (g_signals_data.empty()) {
        if (g_sig_hint)
            SetWindowTextW(g_sig_hint,
                           L"No signals yet. The silent scan saves each alert here automatically.");
        return;
    }
    for (size_t idx : g_sig_view) {
        const auto& e = g_signals_data[idx];
        lv_add(g_signals,
               {wstr(e.date), wstr(e.ticker), wstr(e.label), wstr(e.confidence),
                wstr(sl::fmt_fixed(e.score, 0)), wstr(sl::fmt_fixed(e.model_p * 100.0, 1) + "%"),
                wstr(sl::fmt_money(e.price, 2)),
                e.result_5d ? wstr(sl::fmt_pct(e.result_5d)) : std::wstring(L"-"),
                e.spy_5d ? wstr(sl::fmt_pct(e.spy_5d)) : std::wstring(L"-"),
                wstr(signal_edge_text(e))});
    }
    if (g_sig_hint) {
        std::wstring hint = std::to_wstring(g_signals_data.size()) +
                            L" saved signals. Update results fills the outcome after 5 trading days.";
        SetWindowTextW(g_sig_hint, hint.c_str());
    }
}

void refresh_paper() {
    if (!g_paper_list) return;
    ListView_DeleteAllItems(g_paper_list);
    int n = 0, with_spy = 0, beat = 0;
    double sum_ret = 0.0, sum_edge = 0.0;
    for (const auto& p : g_paper) {
        if (p.entry_price <= 0.0) continue;
        ++n;
        const double ret = (p.last_price / p.entry_price - 1.0) * 100.0;
        sum_ret += ret;
        std::wstring spy_text = L"-", edge_text = L"-";
        if (p.spy_entry && p.spy_last && *p.spy_entry > 0.0) {
            const double sret = (*p.spy_last / *p.spy_entry - 1.0) * 100.0;
            const double edge = ret - sret;
            spy_text = wstr(sl::fmt_pct(sret));
            edge_text = wstr(sl::fmt_signed(edge, 2) + " pts");
            sum_edge += edge;
            ++with_spy;
            if (edge > 0.0) ++beat;
        }
        const double value = 1000.0 * p.last_price / p.entry_price;
        const std::string state =
            (p.last_date.empty() || p.last_date == p.entry_date) ? "entry price"
                                                                  : "updated " + p.last_date;
        lv_add(g_paper_list,
               {wstr(p.entry_date), wstr(p.ticker), wstr(p.label.empty() ? "-" : p.label),
                wstr(sl::fmt_money(p.entry_price, 2)), wstr(sl::fmt_money(p.last_price, 2)),
                wstr(sl::fmt_signed(ret, 2) + "%"), spy_text, edge_text,
                wstr("$" + sl::fmt_money(value, 2)), wstr(state)});
    }
    if (g_paper_summary) {
        std::string line;
        if (n == 0) {
            line = "No paper positions. Check a ticker and press 'Add to paper portfolio' (no real money).";
        } else {
            line = std::to_string(n) + (n == 1 ? " open position" : " open positions");
            line += " | average return " + sl::fmt_signed(sum_ret / n, 2) + "%";
            if (with_spy > 0) {
                line += " | average vs SPY " + sl::fmt_signed(sum_edge / with_spy, 2) + " pts";
                line += " | beat SPY " + std::to_string(beat) + "/" + std::to_string(with_spy);
            }
        }
        SetWindowTextW(g_paper_summary, wstr(line).c_str());
    }
}

void add_paper_from_result() {
    if (!g_have_result) {
        set_status("Run a check first, then add it to the paper portfolio.", cMuted);
        return;
    }
    for (const auto& p : g_paper) {
        if (p.ticker == g_result.ticker) {
            set_status(g_result.ticker + " is already in the paper portfolio.", cMuted);
            return;
        }
    }
    sl::PaperPosition p;
    p.ticker = g_result.ticker;
    p.entry_date = g_result.as_of;
    p.entry_price = g_result.price;
    p.label = g_result.label;
    p.model_p = g_result.model_ok ? g_result.model_score : 0.0;
    p.spy_entry = close_on_or_before(g_collect.benchmark, g_result.as_of);
    p.last_date = g_result.as_of;
    p.last_price = g_result.price;
    p.spy_last = p.spy_entry;
    g_paper.push_back(p);
    const bool saved = save_paper();
    refresh_paper();
    set_status(g_result.ticker + " added to the paper portfolio at " +
                   sl::fmt_money(g_result.price, 2) + (saved ? "." : " (could not save the file)."),
               saved ? cGreen : cRed);
}

void add_paper_from_signal(size_t idx) {
    if (idx >= g_signals_data.size()) return;
    const sl::SignalLogEntry& e = g_signals_data[idx];
    for (const auto& p : g_paper) {
        if (p.ticker == e.ticker) {
            set_status(e.ticker + " is already in the paper portfolio.", cMuted);
            return;
        }
    }
    if (e.price <= 0.0 || e.date.empty()) {
        set_status("This signal has no usable entry price.", cRed);
        return;
    }
    sl::PaperPosition p;
    p.ticker = e.ticker;
    p.entry_date = e.date;
    p.entry_price = e.price;
    p.label = e.label;
    p.model_p = e.model_p;
    p.last_date = e.date;
    p.last_price = e.price;
    g_paper.push_back(p);
    const bool saved = save_paper();
    refresh_paper();
    set_status("Added " + e.ticker + " from the signal log at " + sl::fmt_money(e.price, 2) +
                   (saved ? "." : " (could not save the file)."),
               saved ? cGreen : cRed);
}

std::string overview_text() {
    const sl::Result& r = g_result;
    std::string s;
    s += "\n";
    s += r.name + " (" + r.ticker + ")   |   last price date " + r.as_of;
    if (r.change_1y) s += "   |   1 year " + sl::fmt_pct(r.change_1y);
    s += "\n\nVERDICT\n\n";
    s += r.label + " - confidence " + r.confidence + "   (model tilt " + sl::fmt_signed(r.tilt, 2) +
         " on a -1 to +1 scale)\n\n";
    for (const auto& reason : r.reasons) s += "  - " + reason + "\n";
    if (!r.warnings.empty()) {
        s += "\n\nCAUTIONS\n\n";
        for (const auto& warn : r.warnings) s += "  - " + warn + "\n";
    }
    s += "\n\nKEY NUMBERS\n\n";
    s += "Price: " + sl::fmt_money(r.price, 2) + "\n";
    s += "Last day: " + sl::fmt_pct(r.change_1d) + "\n";
    s += "Last 20 trading days: " + sl::fmt_pct(r.change_20d) + "\n";
    s += "Last year: " + sl::fmt_pct(r.change_1y) + "\n";
    s += "News tone today: " + sl::fmt_num(r.news_tone_today) + "\n";
    s += "News tone, 1-year average: " + sl::fmt_num(r.news_tone_avg) + "\n";
    s += "Article count today: " + sl::fmt_num(r.news_volume_today, 0) + "\n";
    s += "Article count vs normal: " + sl::fmt_num(r.news_volume_z) + " std\n";
    s += "Similar past days found: " + std::to_string(r.analog_count) + "\n";
    if (r.model_ok)
        s += "Trained model: chance to beat SPY in 5 days " +
             sl::fmt_fixed(r.model_score * 100.0, 1) + "%\n";
    if (!r.benchmark_ticker.empty()) s += "Market benchmark: " + r.benchmark_ticker + "\n";
    if (!r.sector_ticker.empty()) {
        std::string v = r.sector_ticker;
        if (r.sector_corr) v += " (correlation " + sl::fmt_fixed(*r.sector_corr, 2) + ")";
        s += "Sector fund: " + v + "\n";
    }
    s += "Chance of an edge by luck: " +
         (r.edge_p ? "p = " + sl::fmt_fixed(*r.edge_p, 2) : std::string("n/a")) + "\n";
    if (!r.earnings_dates.empty())
        s += "SEC result filings: " + std::to_string(r.earnings_dates.size()) + ", last " +
             r.earnings_dates.back() + "\n";
    if (r.earnings_next_est) {
        s += "Next earnings report (estimated): " + *r.earnings_next_est;
        if (r.earnings_days_away)
            s += " (about " + std::to_string(*r.earnings_days_away) + " days away)";
        s += "\n";
    }
    s += "\n\nWHAT FOLLOWED SIMILAR PAST DAYS\n\n";
    for (int h : {1, 5, 20}) {
        s += "After " + std::to_string(h) + " trading day(s)\n";
        s += "  Similar days: " + stats_line(sl::find_stats(r.analog_stats, h)) + "\n";
        s += "  Every day in the history: " + stats_line(sl::find_stats(r.baseline_stats, h)) + "\n";
        const sl::Stats* ex = sl::find_stats(r.excess_stats, h);
        if (ex && !r.benchmark_ticker.empty())
            s += "  Vs market " + r.benchmark_ticker + ": median " + sl::fmt_signed(ex->median, 2) +
                 " points | ahead " + sl::fmt_fixed(ex->win * 100.0, 0) + "% of the time\n";
        const sl::Stats* sec = sl::find_stats(r.sector_excess_stats, h);
        if (sec && !r.sector_ticker.empty())
            s += "  Vs sector fund " + r.sector_ticker + ": median " +
                 sl::fmt_signed(sec->median, 2) + " points | ahead " +
                 sl::fmt_fixed(sec->win * 100.0, 0) + "% of the time\n";
        s += "\n";
    }
    if (r.social.ok) s += "Social: " + r.social.line + "\n\n";
    s += "The full table is in the \"Past matches\" tab. How the app works is in the "
         "\"Method\" tab.\n";
    return s;
}

std::string method_text() {
    std::string s;
    s += "\n";
    s += "HOW THE MATCH WORKS\n\n";
    s += "Each trading day in the price history gets a feature vector: the average tone of the last "
         "five days with news, article volume measured against its own 60-day normal, the 20-day "
         "price move, and 20-day realised volatility. StockLens standardises those features, then "
         "picks the past days nearest to today in that space (weighted Euclidean distance, at least "
         "five trading days apart so one episode cannot fill the list). Days whose 20-day forward "
         "window holds an SEC earnings filing are skipped, because a profit report changes how a "
         "stock trades. It then reports the 1, 5 and 20 day returns that followed those days, next "
         "to the same statistics for every day in the history. The same returns are measured against "
         "SPY and against the sector fund for the company's SEC industry code, so a market-wide move "
         "is not counted as a signal. Finally it picks 600 random baskets of the same size: the "
         "share that shows an edge at least as large as the matched days is the chance figure in the "
         "report.\n\n";
    s += "HOW THE VERDICT IS TRAINED\n\n";
    s += "The Buy / Leans up label does not come from the matched days. It comes from a logistic "
         "model trained with --simulate on 10 years of daily prices for 58 US stocks plus SPY. "
         "Inputs: 5, 20 and 60 day price moves, the 20 and 60 day moves relative to SPY, the "
         "distance from the 200-day average, whether SPY is above its 200-day average, SPY's "
         "20-day move, and where the close sits in its 20-day range. The target is: the stock "
         "beats SPY over the next 5 trading days. Training used 2017 to 2024; the 2025-2026 "
         "test and 8 more stocks (58 in all) never used in training stayed out of sample. Days "
         "above the top 10% score cut say Leans up; days above the top 5% cut say Buy. Low "
         "scores stay No clear edge because low-scoring days did not fall reliably in the "
         "tests. Trading tests charged 0.10% per round trip and compared the signals with "
         "random entries on the same stocks. A 15-hour search in December 2026 tried 166,493 "
         "feature combinations. It found a 3-input market-timing model with much higher "
         "development scores, but on the 8 unseen stocks it made +0.13% per 5-day hold after "
         "costs (53% wins, luck p 0.28), against +1.05% (56% wins, p 0.01) for the model above, "
         "so the deployed model did not change. Full numbers are in simulation_report.md and "
         "marathon/final_report.md. A longer search started on 2026-12-23 uses 2000-2026 "
         "prices for 159 stocks, 12 new unseen stocks and 57 inputs, including volume surge "
         "and moves against the sector fund. The app now computes those same inputs from its "
         "price, volume and sector data, so a winner can be deployed; the deployed model "
         "stays the same until a candidate passes the holdout test.\n\n";
    s += "DATA SOURCES FOR THE LAST RUN\n\n";
    if (!g_have_result) {
        s += "No run yet. Enter a ticker and press Analyze.\n";
    } else {
        for (const auto& src : g_collect.sources)
            s += "- " + src.name + ": " + src.status + " - " + src.detail + "\n";
        for (const auto& note : g_collect.notes) s += "- Note: " + note + "\n";
    }
    s += "TRAY AND SILENT SCAN\n\n";
    s += "Closing the window hides StockLens in the tray. The tray menu has Open, Silent scan, "
         "Scan now and Exit. When silent scan is on and the window is hidden, a low-priority "
         "background thread reads each watchlist ticker about every 15 minutes and pauses "
         "between tickers. It uses the light data set: daily prices, SPY, the sector fund and "
         "cached SEC dates. A ticker gets a notification only when the trained model says Buy "
         "or Leans up, today's news tone is not very negative, and the next earnings report is "
         "not estimated to fall within 7 days. The score starts at 70 for Buy or 55 for Leans "
         "up, then adds points for positive news tone, heavy coverage and High confidence. Each "
         "ticker notifies at most once in 12 hours. Each alert is saved to signals.csv.\n\n";
    s += "VERDICT HISTORY, EARNINGS, SIGNAL LOG AND PAPER PORTFOLIO\n\n";
    s += "The Overview page draws the model score for the last 60 trading days. Each score "
         "uses only price data up to that day, so it matches what the app would have said then. "
         "The next earnings date is estimated from the last SEC result filing dates (about one "
         "report every 91 days). When it falls within 7 days, the app adds a caution and sends "
         "no alert. The Signals tab lists every alert the silent scan or --scan fired, with "
         "the 5-trading-day result filled in later by Update results. The Paper tab tracks a "
         "$1,000 paper position per ticker you add, next to the same move in SPY. No real money "
         "is used. Data files live in %LOCALAPPDATA%\\StockLens (signals.csv, paper.csv).\n\n";
    s += "\nKEYBOARD\n\n";
    s += "F5 runs a check. Ctrl+S saves the report. Enter in the ticker box runs a check. "
         "Enter in the watchlist box adds the ticker.\n\n";
    s += "NOT INCLUDED\n\n";
    s += "X (Twitter) needs a paid API, so its posts are not read. The app uses free public sources "
         "with no key: Yahoo Finance, GDELT, SEC EDGAR, two Reddit archives and StockTwits.\n\n";
    s += "DISCLAIMER\n\n";
    s += "This is a statistics tool, not financial advice. Past reactions to similar news do not "
         "repeat on demand. Many things move a price: earnings, rates, index flows, single headlines. "
         "Use these numbers as one input, never as a signal to trade on its own.\n";
    return s;
}

int watch_verdict_rank(const std::string& label) {
    if (label == "Buy") return 4;
    if (label == "Leans up") return 3;
    if (label == "No clear edge") return 2;
    if (label == "Leans down") return 1;
    if (label == "Sell") return 0;
    return -1;
}

int watch_conf_rank(const std::string& confidence) {
    if (confidence == "High") return 2;
    if (confidence == "Moderate") return 1;
    if (confidence == "Low") return 0;
    return -1;
}

void refresh_watch() {
    {
        std::lock_guard<std::mutex> lock(g_scan_mu);
        g_scan_tickers.clear();
        for (const auto& r : g_watch) g_scan_tickers.push_back(r.ticker);
    }
    if (!g_wl_list) return;

    // Build the visible row order: optional Buy-only filter, then sort.
    g_wl_view.clear();
    for (size_t i = 0; i < g_watch.size(); ++i) {
        if (g_wl_filter_buy && g_watch[i].label != "Buy") continue;
        g_wl_view.push_back(i);
    }
    if (g_wl_sort_col >= 0) {
        const int col = g_wl_sort_col;
        auto key_less = [col](const WatchRow& a, const WatchRow& b) -> int {
            switch (col) {
            case 0:
                return a.ticker < b.ticker ? -1 : (a.ticker > b.ticker ? 1 : 0);
            case 1: {
                const std::string sa = a.sector.empty() ? "-" : a.sector;
                const std::string sb = b.sector.empty() ? "-" : b.sector;
                return sa < sb ? -1 : (sa > sb ? 1 : 0);
            }
            case 2:
                return a.price < b.price ? -1 : (a.price > b.price ? 1 : 0);
            case 3: {
                const double x = a.change_1d.value_or(-1e9), y = b.change_1d.value_or(-1e9);
                return x < y ? -1 : (x > y ? 1 : 0);
            }
            case 4: {
                const double x = a.change_20d.value_or(-1e9), y = b.change_20d.value_or(-1e9);
                return x < y ? -1 : (x > y ? 1 : 0);
            }
            case 5: {
                const double x = a.has_model ? a.model_p : -1.0;
                const double y = b.has_model ? b.model_p : -1.0;
                return x < y ? -1 : (x > y ? 1 : 0);
            }
            case 6: {
                const int ra = watch_verdict_rank(a.label), rb = watch_verdict_rank(b.label);
                if (ra != rb) return ra < rb ? -1 : 1;
                const double x = a.has_model ? a.model_p : -1.0;
                const double y = b.has_model ? b.model_p : -1.0;
                return x < y ? -1 : (x > y ? 1 : 0);
            }
            case 7: {
                const int ra = watch_conf_rank(a.confidence), rb = watch_conf_rank(b.confidence);
                return ra < rb ? -1 : (ra > rb ? 1 : 0);
            }
            case 8:
                return a.note < b.note ? -1 : (a.note > b.note ? 1 : 0);
            default:
                return a.state < b.state ? -1 : (a.state > b.state ? 1 : 0);
            }
        };
        std::stable_sort(g_wl_view.begin(), g_wl_view.end(), [&](size_t ia, size_t ib) {
            const WatchRow& a = g_watch[ia];
            const WatchRow& b = g_watch[ib];
            const int c = key_less(a, b);
            if (c != 0) return g_wl_sort_desc ? c > 0 : c < 0;
            return a.ticker < b.ticker;
        });
    }

    ListView_DeleteAllItems(g_wl_list);
    for (size_t idx : g_wl_view) {
        const WatchRow& r = g_watch[idx];
        std::string sector_s = "-";
        if (!r.sector.empty()) {
            sector_s = r.sector;
            if (r.sector_change_20d)
                sector_s += " " + sl::fmt_signed(*r.sector_change_20d, 1) + "%";
        }
        const std::string model_s =
            r.has_model ? sl::fmt_fixed(r.model_p * 100.0, 1) + "%" : "-";
        lv_add(g_wl_list,
               {wstr(r.ticker), wstr(sector_s),
                r.price > 0 ? wstr(sl::fmt_money(r.price, 2)) : std::wstring(L"-"),
                r.change_1d ? wstr(sl::fmt_pct(r.change_1d)) : std::wstring(L"-"),
                r.change_20d ? wstr(sl::fmt_pct(r.change_20d)) : std::wstring(L"-"),
                wstr(model_s), wstr(r.label.empty() ? "-" : r.label),
                wstr(r.confidence.empty() ? "-" : r.confidence), wstr(r.note), wstr(r.state)});
    }
    if (g_wl_hint) {
        std::wstring hint;
        if (g_watch.empty())
            hint = L"Add a ticker to start a watchlist.";
        else if (g_wl_view.empty())
            hint = L"No Buy verdict in the watchlist right now.";
        else
            hint = L"Click a column header to sort. Double-click a row for a full check.";
        SetWindowTextW(g_wl_hint, hint.c_str());
    }
}

void update_kpi() {
    const sl::Result& r = g_result;
    g_kpi[0] = {L"PRICE", wstr(sl::fmt_money(r.price, 2)), wstr(r.as_of), cText};
    g_kpi[1] = {L"TODAY", wstr(sl::fmt_pct(r.change_1d)), L"since last close",
                change_color(r.change_1d)};
    g_kpi[2] = {L"20 DAYS", wstr(sl::fmt_pct(r.change_20d)), L"trading days",
                change_color(r.change_20d)};
    std::wstring sub = (r.model_ok || r.analog_count > 0) ? wstr(r.confidence + " confidence")
                                                         : L"no model";
    g_kpi[3] = {L"VERDICT", wstr(r.label), sub, verdict_color(r.label)};
    if (g_kpi_hwnd) InvalidateRect(g_kpi_hwnd, nullptr, TRUE);
}

void reset_kpi_defaults() {
    g_kpi[0] = {L"PRICE", L"-", L"", cText};
    g_kpi[1] = {L"TODAY", L"-", L"", cMuted};
    g_kpi[2] = {L"20 DAYS", L"-", L"", cMuted};
    g_kpi[3] = {L"VERDICT", L"Not checked", L"Press Analyze", cMuted};
    if (g_kpi_hwnd) InvalidateRect(g_kpi_hwnd, nullptr, TRUE);
}

// ---------------------------------------------------------------------------
// Settings, theme switch
// ---------------------------------------------------------------------------

std::string settings_file() {
    return app_data_file("settings.txt");
}

void load_settings() {
    FILE* f = _wfopen(wstr(settings_file()).c_str(), L"rb");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        std::string s = sl::trim(line);
        if (sl::starts_with(s, "dark=")) g_dark = s.substr(5) == "1";
        else if (sl::starts_with(s, "scan=")) g_scan_on.store(s.substr(5) == "1");
        else if (sl::starts_with(s, "hint=")) g_hint_shown = s.substr(5) == "1";
    }
    fclose(f);
}

void save_settings() {
    FILE* f = _wfopen(wstr(settings_file()).c_str(), L"wb");
    if (!f) return;
    std::fprintf(f, "dark=%d\nscan=%d\nhint=%d\n", g_dark ? 1 : 0,
                 g_scan_on.load() ? 1 : 0, g_hint_shown ? 1 : 0);
    fclose(f);
}

void apply_theme() {
    set_theme_colors(g_dark);
    recreate_brushes();
    for (HWND lv : {g_matches, g_news, g_social, g_wl_list, g_signals, g_paper_list}) {
        if (!lv) continue;
        ListView_SetBkColor(lv, cCard);
        ListView_SetTextBkColor(lv, cCard);
        ListView_SetTextColor(lv, cText);
        HWND hdr = ListView_GetHeader(lv);
        if (hdr) InvalidateRect(hdr, nullptr, TRUE);
    }
    if (g_progress) {
        SendMessageW(g_progress, PBM_SETBARCOLOR, 0, (LPARAM)cAccent);
        SendMessageW(g_progress, PBM_SETBKCOLOR, 0, (LPARAM)cProgressBg);
    }
    for (HWND h : {g_overview, g_method}) {
        if (h && is_rich_control(h)) SendMessageW(h, EM_SETBKGNDCOLOR, 0, (LPARAM)cCard);
    }
    if (g_overview)
        set_rich_text(g_overview,
                      g_have_result ? overview_text() : "Run a check to see the summary.", true);
    if (g_method) set_rich_text(g_method, method_text(), false);
    if (g_have_result)
        update_kpi();
    else
        reset_kpi_defaults();
    if (g_chart) InvalidateRect(g_chart, nullptr, TRUE);
    if (g_hist_chart) InvalidateRect(g_hist_chart, nullptr, TRUE);
    if (g_wl_buyonly) InvalidateRect(g_wl_buyonly, nullptr, TRUE);
    RedrawWindow(g_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void toggle_theme() {
    g_dark = !g_dark;
    save_settings();
    apply_theme();
}

void show_page(int sel);

void show_result(DonePayload* p) {
    g_result = std::move(p->result);
    g_collect = std::move(p->collect);
    g_report = std::move(p->report);
    g_have_result = true;

    update_kpi();
    set_rich_text(g_overview, overview_text(), true);

    g_chart_prices.clear();
    if (g_collect.prices.size() > 252)
        g_chart_prices.assign(g_collect.prices.end() - 252, g_collect.prices.end());
    else
        g_chart_prices = g_collect.prices;
    g_chart_marks.clear();
    for (const auto& a : g_result.analogs) g_chart_marks.push_back(a.date);
    if (g_chart) InvalidateRect(g_chart, nullptr, TRUE);
    if (g_hist_chart) InvalidateRect(g_hist_chart, nullptr, TRUE);

    ListView_DeleteAllItems(g_matches);
    for (const auto& a : g_result.analogs) {
        lv_add(g_matches, {wstr(a.date), wstr(sl::fmt_fixed(a.distance, 2)),
                           wstr(sl::fmt_num(a.tone, 2)), wstr(sl::fmt_signed(a.volz, 1)),
                           wstr(sl::fmt_signed(a.mom20, 1) + "%"), wstr(sl::fmt_pct(a.fwd1)),
                           wstr(sl::fmt_pct(a.fwd5)), wstr(sl::fmt_pct(a.fwd20))});
    }
    if (g_result.analog_count == 0) {
        SetWindowTextW(g_matches_note,
                       L"No past day had all four measures. See Cautions in Overview.");
    } else {
        std::string note = std::to_string(g_result.analog_count) +
                           " matched days. Lower distance means more alike. Edge p = ";
        note += g_result.edge_p ? sl::fmt_fixed(*g_result.edge_p, 2) : "n/a";
        SetWindowTextW(g_matches_note, wstr(note).c_str());
    }

    ListView_DeleteAllItems(g_news);
    g_news_list = g_collect.headlines;
    for (const auto& h : g_news_list) {
        lv_add(g_news, {wstr(h.date), wstr(h.source), wstr(h.title), wstr(h.domain)});
    }
    if (g_news_list.empty()) lv_add(g_news, {L"-", L"-", L"No headlines were found this run.", L"-"});

    ListView_DeleteAllItems(g_social);
    g_social_urls.clear();
    for (const auto& m : g_collect.stocktwits.messages) {
        std::wstring tag = m.sentiment.empty() ? L"-" : wstr(m.sentiment);
        lv_add(g_social, {wstr(m.date), L"StockTwits", tag, wstr(m.body)});
        g_social_urls.push_back(m.url);
    }
    for (const auto& post : g_collect.reddit) {
        std::wstring tag = wstr(post.subreddit + " - " + std::to_string(post.score) + " pts");
        lv_add(g_social, {wstr(post.date), L"Reddit", tag, wstr(post.title)});
        g_social_urls.push_back(post.url);
    }
    if (g_social_urls.empty()) lv_add(g_social, {L"-", L"-", L"-", L"No social messages were read."});

    set_rich_text(g_method, method_text(), false);

    for (auto& wr : g_watch) {
        if (wr.ticker == g_result.ticker) {
            wr.price = g_result.price;
            wr.change_1d = g_result.change_1d;
            wr.change_20d = g_result.change_20d;
            wr.label = g_result.label;
            wr.confidence = g_result.confidence;
            wr.state = "checked";
            wr.has_model = g_result.model_ok;
            wr.model_p = g_result.model_score;
            wr.sector = g_result.sector_ticker;
            wr.sector_change_20d = g_result.sector_change_20d;
            wr.note.clear();
            if (g_result.earnings_soon && g_result.earnings_days_away)
                wr.note = "earnings ~" + std::to_string(*g_result.earnings_days_away) + "d";
        }
    }
    refresh_watch();

    std::string msg = g_result.ticker + ": " + g_result.label + " (" + g_result.confidence +
                      " confidence). " + std::to_string(g_result.analog_count) +
                      " past days matched. " + sl::fmt_fixed(p->seconds, 1) + " s.";
    set_status(msg, cGreen);
    set_busy(false);
    TabCtrl_SetCurSel(g_tabs, 0);
    show_page(0);
}

void start_full(HWND hwnd, std::string ticker);
void show_page(int sel);

void run_full_job(HWND hwnd, std::string ticker) {
    const auto started = std::chrono::steady_clock::now();
    try {
        sl::CollectResult c = sl::collect(
            ticker,
            [hwnd](const std::string& msg) {
                PostMessageW(hwnd, WM_APP_PROGRESS_MSG, 0, (LPARAM)new std::string(msg));
            },
            false);
        if (sl::stop_requested()) {
            PostMessageW(hwnd, WM_APP_STOPPED_MSG, 0, 0);
            return;
        }
        PostMessageW(hwnd, WM_APP_PROGRESS_MSG, 0,
                     (LPARAM)new std::string("Matching past days and running the shuffle test..."));
        sl::Result r = sl::analyze(c.ticker, c.name, c.prices, c.news_daily, c.headlines, c.reddit,
                                   c.stocktwits, c.benchmark, c.sector_block, c.earnings);
        if (sl::stop_requested()) {
            PostMessageW(hwnd, WM_APP_STOPPED_MSG, 0, 0);
            return;
        }
        std::string rep = sl::render_report(r, c);
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        DonePayload* p = new DonePayload{std::move(c), std::move(r), std::move(rep), secs};
        PostMessageW(hwnd, WM_APP_DONE_MSG, 0, (LPARAM)p);
    } catch (const std::exception& e) {
        if (sl::stop_requested()) {
            PostMessageW(hwnd, WM_APP_STOPPED_MSG, 0, 0);
            return;
        }
        PostMessageW(hwnd, WM_APP_ERROR_MSG, 0, (LPARAM)new std::string(e.what()));
    }
}

void run_watch_job(HWND hwnd, std::vector<std::string> tickers) {
    for (size_t i = 0; i < tickers.size(); ++i) {
        if (sl::stop_requested()) break;
        const std::string t = tickers[i];
        std::string msg = "Checking " + t + " (" + std::to_string(i + 1) + "/" +
                          std::to_string(tickers.size()) + ") with light data...";
        PostMessageW(hwnd, WM_APP_PROGRESS_MSG, 0, (LPARAM)new std::string(msg));
        WatchRow row;
        row.ticker = t;
        try {
            sl::CollectResult c = sl::collect(t, [](const std::string&) {}, true);
            sl::Result r = sl::analyze(t, c.name, c.prices, c.news_daily, {}, {}, {}, c.benchmark,
                                       c.sector_block, c.earnings);
            row.price = r.price;
            row.change_1d = r.change_1d;
            row.change_20d = r.change_20d;
            row.label = r.label;
            row.confidence = r.confidence;
            row.has_model = r.model_ok;
            row.model_p = r.model_score;
            row.sector = r.sector_ticker;
            row.sector_change_20d = r.sector_change_20d;
            if (r.earnings_soon && r.earnings_days_away)
                row.note = "earnings ~" + std::to_string(*r.earnings_days_away) + "d";
            row.state = "checked";
        } catch (const std::exception& e) {
            if (sl::stop_requested()) break;
            row.state = std::string("failed: ") + e.what();
            if (row.state.size() > 120) row.state = row.state.substr(0, 117) + "...";
        }
        PostMessageW(hwnd, WM_APP_WATCHROW_MSG, 0, (LPARAM)new WatchRow(row));
    }
    PostMessageW(hwnd, WM_APP_WATCHDONE_MSG, 0, 0);
}

struct SignalOutcomeUpdate {
    long long unix = 0;
    std::string ticker, date, result_date;
    double result_5d = 0.0, spy_5d = 0.0;
};

// Background job: fill the 5-trading-day outcome of saved alerts. Reads prices
// with the light collector; never touches UI state (posts messages instead).
void run_signals_update_job(HWND hwnd) {
    std::string message;
    int updated = 0;
    try {
        std::vector<sl::SignalLogEntry> entries = load_signals();
        const long long today = sl::parse_iso_day(sl::today_iso());
        std::map<std::string, std::vector<size_t>> by_ticker;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].result_5d) continue;
            const long long d = sl::parse_iso_day(entries[i].date);
            if (d < 0 || today - d < 7) continue;  // 5 trading days need at least 7 calendar days
            by_ticker[entries[i].ticker].push_back(i);
        }
        if (by_ticker.empty()) {
            message = "No signals are old enough for a 5-day result yet.";
        } else {
            std::vector<SignalOutcomeUpdate> updates;
            for (auto& kv : by_ticker) {
                if (sl::stop_requested()) break;
                const std::string& t = kv.first;
                PostMessageW(hwnd, WM_APP_PROGRESS_MSG, 0,
                             (LPARAM)new std::string("Updating 5-day results for " + t + "..."));
                try {
                    sl::CollectResult c = sl::collect(t, [](const std::string&) {}, true);
                    for (size_t i : kv.second) {
                        double r5 = 0.0, s5 = 0.0;
                        std::string rdate;
                        if (sl::signal_outcome(c.prices, c.benchmark, entries[i].date, r5, s5,
                                               rdate)) {
                            SignalOutcomeUpdate u;
                            u.unix = entries[i].unix;
                            u.ticker = entries[i].ticker;
                            u.date = entries[i].date;
                            u.result_date = rdate;
                            u.result_5d = r5;
                            u.spy_5d = s5;
                            updates.push_back(u);
                        }
                    }
                } catch (const std::exception& e) {
                    message = std::string("Some results failed: ") + e.what();
                }
            }
            if (!updates.empty()) {
                std::lock_guard<std::mutex> lock(g_store_mu);
                std::vector<sl::SignalLogEntry> cur = load_signals_locked();
                for (auto& e : cur) {
                    for (const auto& u : updates) {
                        if (e.unix == u.unix && e.ticker == u.ticker && e.date == u.date) {
                            e.result_date = u.result_date;
                            e.result_5d = u.result_5d;
                            e.spy_5d = u.spy_5d;
                            ++updated;
                            break;
                        }
                    }
                }
                if (updated > 0)
                    write_file_atomic(app_data_file("signals.csv"), sl::signals_to_csv(cur));
            }
            if (message.empty()) {
                if (updated > 0)
                    message = "Updated " + std::to_string(updated) + " signal result" +
                              (updated == 1 ? "." : "s.");
                else if (sl::stop_requested())
                    message = "Stopped.";
                else
                    message = "No signal has 5 trading days of prices yet.";
            }
        }
    } catch (const std::exception& e) {
        message = std::string("Could not update signal results: ") + e.what();
    }
    PostMessageW(hwnd, WM_APP_SIGDONE_MSG, 0, (LPARAM)new std::string(message));
}

// Background job: refresh the latest close and SPY close of each paper position.
void run_paper_update_job(HWND hwnd, std::vector<sl::PaperPosition> positions) {
    PaperDonePayload* done = new PaperDonePayload();
    done->positions = positions;
    try {
        std::vector<std::string> tickers;
        for (const auto& p : positions) {
            if (std::find(tickers.begin(), tickers.end(), p.ticker) == tickers.end())
                tickers.push_back(p.ticker);
        }
        struct PxSeries {
            std::vector<sl::PriceDay> prices, bench;
        };
        std::map<std::string, PxSeries> data;
        std::string last_err;
        for (const std::string& t : tickers) {
            if (sl::stop_requested()) break;
            PostMessageW(hwnd, WM_APP_PROGRESS_MSG, 0,
                         (LPARAM)new std::string("Reading latest prices for " + t + "..."));
            try {
                sl::CollectResult c = sl::collect(t, [](const std::string&) {}, true);
                PxSeries& px = data[t];
                px.prices = c.prices;
                px.bench = c.benchmark;
            } catch (const std::exception& e) {
                last_err = e.what();
            }
        }
        int updated = 0;
        for (auto& p : positions) {
            auto it = data.find(p.ticker);
            if (it == data.end() || it->second.prices.empty()) continue;
            const sl::PriceDay& last = it->second.prices.back();
            if (last.close <= 0.0) continue;
            p.last_price = last.close;
            p.last_date = last.date;
            if (!p.spy_entry) p.spy_entry = close_on_or_before(it->second.bench, p.entry_date);
            const auto spy_now = close_on_or_before(it->second.bench, last.date);
            if (spy_now) p.spy_last = spy_now;
            ++updated;
        }
        done->ok = updated > 0;
        if (updated > 0) {
            done->message = "Updated " + std::to_string(updated) + " paper position" +
                            (updated == 1 ? "." : "s.");
        } else if (sl::stop_requested()) {
            done->message = "Stopped.";
        } else {
            done->message = last_err.empty()
                                ? "Could not read prices for the paper positions."
                                : "Could not read prices: " + last_err;
        }
    } catch (const std::exception& e) {
        done->ok = false;
        done->message = std::string("Could not update the paper portfolio: ") + e.what();
    }
    PostMessageW(hwnd, WM_APP_PAPERDONE_MSG, 0, (LPARAM)done);
}

void start_signals_update(HWND hwnd) {
    if (g_busy) return;
    set_status("Updating signal results...", cAccent);
    set_busy(true);
    sl::reset_stop();
    std::thread(run_signals_update_job, hwnd).detach();
}

void start_paper_update(HWND hwnd) {
    if (g_busy) return;
    if (g_paper.empty()) {
        set_status("No paper positions to update.", cMuted);
        return;
    }
    set_status("Updating paper portfolio prices...", cAccent);
    set_busy(true);
    sl::reset_stop();
    std::thread(run_paper_update_job, hwnd, g_paper).detach();
}

void start_full(HWND hwnd, std::string ticker) {
    if (g_busy) return;
    ticker = sl::to_upper(sl::trim(ticker));
    if (!ticker.empty() && ticker[0] == '$') ticker.erase(0, 1);
    if (!valid_ticker(ticker)) {
        MessageBoxW(hwnd,
                    L"Enter a ticker such as AAPL, MSFT or TSLA. Use letters, numbers, '.', '-' or "
                    L"'^'.",
                    L"StockLens", MB_OK | MB_ICONINFORMATION);
        return;
    }
    SetWindowTextW(g_ticker, wstr(ticker).c_str());
    set_status("Starting check for " + ticker + "...", cAccent);
    set_busy(true);
    sl::reset_stop();
    std::thread(run_full_job, hwnd, ticker).detach();
}

void add_watch_ticker() {
    wchar_t buf[64] = {};
    GetWindowTextW(g_wl_input, buf, 63);
    std::string t = sl::to_upper(sl::trim(nstr(buf)));
    if (!t.empty() && t[0] == '$') t.erase(0, 1);
    if (!valid_ticker(t)) {
        set_status("Enter a ticker to add, such as AAPL.", cRed);
        return;
    }
    for (const auto& row : g_watch) {
        if (row.ticker == t) {
            set_status(t + " is already in the watchlist.", cMuted);
            return;
        }
    }
    WatchRow row;
    row.ticker = t;
    g_watch.push_back(row);
    SetWindowTextW(g_wl_input, L"");
    refresh_watch();
    set_status(t + " added. Press Check watchlist to read it.", cMuted);
}

void remove_watch_ticker() {
    int sel = ListView_GetNextItem(g_wl_list, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_wl_view.size()) return;
    const size_t idx = g_wl_view[(size_t)sel];
    if (idx >= g_watch.size()) return;
    std::string t = g_watch[idx].ticker;
    g_watch.erase(g_watch.begin() + (long)idx);
    refresh_watch();
    set_status(t + " removed.", cMuted);
}

void add_selected_signal_to_paper() {
    if (!g_signals) return;
    const int sel = ListView_GetNextItem(g_signals, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_sig_view.size()) {
        set_status("Select a signal first.", cMuted);
        return;
    }
    add_paper_from_signal(g_sig_view[(size_t)sel]);
}

void remove_selected_signal() {
    if (!g_signals) return;
    const int sel = ListView_GetNextItem(g_signals, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_sig_view.size()) {
        set_status("Select a signal first.", cMuted);
        return;
    }
    const size_t idx = g_sig_view[(size_t)sel];
    if (idx >= g_signals_data.size()) return;
    const sl::SignalLogEntry e = g_signals_data[idx];
    std::vector<sl::SignalLogEntry> all = load_signals();
    for (auto it = all.begin(); it != all.end(); ++it) {
        if (it->unix == e.unix && it->ticker == e.ticker && it->date == e.date) {
            all.erase(it);
            break;
        }
    }
    save_signals(all);
    refresh_signals();
    set_status(e.ticker + " signal removed from the log.", cMuted);
}

void remove_paper_position() {
    if (!g_paper_list) return;
    const int sel = ListView_GetNextItem(g_paper_list, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_paper.size()) {
        set_status("Select a paper position first.", cMuted);
        return;
    }
    const std::string t = g_paper[(size_t)sel].ticker;
    g_paper.erase(g_paper.begin() + sel);
    save_paper();
    refresh_paper();
    set_status(t + " removed from the paper portfolio.", cMuted);
}

void check_watchlist() {
    if (g_busy || g_watch.empty()) return;
    std::vector<std::string> tickers;
    for (const auto& r : g_watch) tickers.push_back(r.ticker);
    set_status("Checking the watchlist with light data...", cAccent);
    set_busy(true);
    sl::reset_stop();
    std::thread(run_watch_job, g_hwnd, tickers).detach();
}

// ---------------------------------------------------------------------------
// Tray icon and silent scan
// ---------------------------------------------------------------------------

void tray_add(HWND hwnd) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY_MSG;
    nid.hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(101));
    wcscpy(nid.szTip, g_scan_on.load() ? L"StockLens - silent scan is on"
                                       : L"StockLens - silent scan is off");
    if (g_tray_added)
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    else
        g_tray_added = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    g_nid = nid;
}

void tray_update_tip() {
    if (!g_tray_added) return;
    NOTIFYICONDATAW nid = g_nid;
    nid.uFlags = NIF_TIP;
    wcscpy(nid.szTip, g_scan_on.load() ? L"StockLens - silent scan is on"
                                       : L"StockLens - silent scan is off");
    Shell_NotifyIconW(NIM_MODIFY, &nid);
    g_nid = nid;
}

void tray_notify(const std::wstring& title, const std::wstring& text) {
    if (!g_tray_added) return;
    NOTIFYICONDATAW nid = g_nid;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    nid.uTimeout = 10000;
    wcsncpy(nid.szInfoTitle, title.c_str(), 63);
    nid.szInfoTitle[63] = L'\0';
    wcsncpy(nid.szInfo, text.c_str(), 255);
    nid.szInfo[255] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void show_from_tray(HWND hwnd) {
    g_hidden.store(false);
    ShowWindow(hwnd, SW_SHOW);
    ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

void hide_to_tray(HWND hwnd) {
    g_hidden.store(true);
    ShowWindow(hwnd, SW_HIDE);
    if (!g_hint_shown) {
        g_hint_shown = true;
        save_settings();
        tray_notify(L"StockLens is still running",
                    L"It hides in the tray and scans your watchlist quietly. You will get a note "
                    L"when a stock looks like it could rise.");
    }
    if (g_scan_wake) SetEvent(g_scan_wake);
}

void request_exit(HWND hwnd) {
    g_quit = true;
    g_scan_exit.store(true);
    sl::request_stop();
    if (g_scan_wake) SetEvent(g_scan_wake);
    if (g_busy) {
        g_close_pending = true;
        g_hidden.store(true);
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    DestroyWindow(hwnd);
}

void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ID_TRAY_SHOW, L"Open StockLens");
    AppendMenuW(menu, MF_STRING | (g_scan_on.load() ? MF_CHECKED : 0), ID_TRAY_SCAN,
                L"Silent scan for chances");
    AppendMenuW(menu, MF_STRING, ID_TRAY_CHECKNOW, L"Scan the watchlist now");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");
    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

// Low-priority loop. Runs only while the window is hidden in the tray and no
// window job is active. One light read per watchlist ticker, with rests.
void run_scanner() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    sl::set_fast_mode(true);
    const DWORD cycle_ms = 15u * 60u * 1000u;
    std::map<std::string, long long> alerted;
    while (!g_scan_exit.load()) {
        WaitForSingleObject(g_scan_wake, cycle_ms);
        if (g_scan_exit.load()) break;
        const bool manual = g_scan_now.exchange(false);
        if ((!g_scan_on.load() && !manual) || !g_hidden.load() || g_job_running.load())
            continue;
        std::vector<std::string> tickers;
        {
            std::lock_guard<std::mutex> lock(g_scan_mu);
            tickers = g_scan_tickers;
        }
        for (size_t i = 0; i < tickers.size(); ++i) {
            if (g_scan_exit.load() || (!g_scan_on.load() && !manual) || !g_hidden.load() ||
                g_job_running.load())
                break;
            if (sl::stop_requested()) sl::reset_stop();
            const std::string t = tickers[i];
            try {
                sl::CollectResult c = sl::collect(t, [](const std::string&) {}, true);
                if (sl::stop_requested()) break;
                sl::Result r = sl::analyze(t, c.name, c.prices, c.news_daily, {}, {}, {}, c.benchmark,
                                           c.sector_block, c.earnings);
                if (g_scan_exit.load()) break;
                sl::Signal sig = sl::signal_for(r);
                if (sig.fire) {
                    const long long now = (long long)std::time(nullptr);
                    auto seen = alerted.find(t);
                    if (seen == alerted.end() || now - seen->second > 12LL * 3600LL) {
                        alerted[t] = now;
                        sl::SignalLogEntry entry;
                        entry.unix = now;
                        entry.date = r.as_of;
                        entry.ticker = t;
                        entry.label = r.label;
                        entry.confidence = r.confidence;
                        entry.score = sig.score;
                        entry.model_p = r.model_score;
                        entry.price = r.price;
                        entry.source = "scan";
                        append_signal_entry(entry);
                        AlertPayload* p = new AlertPayload{
                            t, sig.title, sig.detail,
                            "possible rise: " + sl::fmt_fixed(sig.score, 0) + "/100"};
                        PostMessageW(g_hwnd, WM_APP_ALERT_MSG, 0, (LPARAM)p);
                    }
                }
            } catch (...) {
                // A failed source is not an alert. Try again next cycle.
            }
            // Rest between tickers so the scan stays light.
            for (int k = 0; k < 32; ++k) {
                if (g_scan_exit.load() || (!g_scan_on.load() && !manual) || !g_hidden.load() ||
                    g_job_running.load())
                    break;
                Sleep(250);
            }
        }
    }
}

void save_report() {
    if (!g_have_result || g_report.empty()) return;
    std::wstring def =
        L"StockLens_" + wstr(safe_ticker(g_result.ticker)) + L"_" + wstr(g_result.as_of) + L".md";
    wchar_t path[MAX_PATH] = {};
    wcsncpy(path, def.c_str(), MAX_PATH - 1);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Markdown (*.md)\0*.md\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"md";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return;
    FILE* f = _wfopen(path, L"wb");
    if (!f) {
        MessageBoxW(g_hwnd, L"Could not write the file.", L"StockLens", MB_OK | MB_ICONERROR);
        return;
    }
    fwrite(g_report.data(), 1, g_report.size(), f);
    fclose(f);
    set_status("Report saved to " + nstr(path), cGreen);
}

void show_page(int sel) {
    for (int i = 0; i < kPageCount; ++i)
        if (g_pages[i]) ShowWindow(g_pages[i], i == sel ? SW_SHOW : SW_HIDE);
}

HWND create_text_host(HWND parent, int id) {
    const DWORD style = WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                        ES_AUTOVSCROLL | WS_BORDER;
    HWND h = nullptr;
    if (g_rich)
        h = CreateWindowExW(0, L"RICHEDIT50W", L"", style, 0, 0, 0, 0, parent, (HMENU)(INT_PTR)id,
                            g_inst, nullptr);
    if (!h)
        h = CreateWindowExW(0, L"EDIT", L"", style, 0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_inst,
                            nullptr);
    if (h) {
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELONG(S(10), S(10)));
        if (is_rich_control(h)) {
            SendMessageW(h, EM_SETBKGNDCOLOR, 0, (LPARAM)cCard);
            SendMessageW(h, EM_EXLIMITTEXT, 0, 2000000);
        } else {
            SendMessageW(h, EM_SETLIMITTEXT, 2000000, 0);
        }
    }
    return h;
}

void layout_all(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    const int m = S(16);

    MoveWindow(g_title, S(58), S(7), S(420), S(30), TRUE);
    MoveWindow(g_subtitle, S(59), S(40), S(540), S(20), TRUE);
    MoveWindow(g_save, W - m - S(136), S(18), S(136), S(32), TRUE);
    MoveWindow(g_theme, W - m - S(136) - S(8) - S(126), S(18), S(126), S(32), TRUE);

    MoveWindow(g_ticker_label, m, S(74), S(42), S(18), TRUE);
    MoveWindow(g_ticker, S(64), S(66), S(120), S(30), TRUE);
    MoveWindow(g_analyze, S(196), S(66), S(100), S(30), TRUE);
    MoveWindow(g_stop, S(306), S(66), S(66), S(30), TRUE);
    MoveWindow(g_status, S(388), S(72), W - S(388) - m, S(20), TRUE);
    MoveWindow(g_progress, 0, S(100), W, S(4), TRUE);

    const int tabY = S(112);
    int tabH = H - tabY - S(30);
    if (tabH < S(120)) tabH = S(120);
    MoveWindow(g_tabs, m, tabY, W - 2 * m, tabH, TRUE);

    RECT pr{0, 0, W - 2 * m, tabH};
    TabCtrl_AdjustRect(g_tabs, FALSE, &pr);
    const int px = m + pr.left, py = tabY + pr.top;
    const int pw = pr.right - pr.left, ph = pr.bottom - pr.top;
    for (int i = 0; i < kPageCount; ++i) MoveWindow(g_pages[i], px, py, pw, ph, TRUE);

    MoveWindow(g_footer, m, H - S(23), W - 2 * m, S(18), TRUE);

    if (g_kpi_hwnd) MoveWindow(g_kpi_hwnd, S(8), S(8), pw - S(16), S(84), TRUE);
    if (g_paper_add) MoveWindow(g_paper_add, pw - S(8) - S(170), S(96), S(170), S(28), TRUE);
    if (g_chart) MoveWindow(g_chart, S(8), S(130), pw - S(16), S(156), TRUE);
    if (g_hist_chart) MoveWindow(g_hist_chart, S(8), S(292), pw - S(16), S(90), TRUE);
    if (g_overview) {
        int eh = ph - S(388);
        if (eh < S(60)) eh = S(60);
        MoveWindow(g_overview, S(8), S(388), pw - S(16), eh, TRUE);
    }
    if (g_matches) {
        MoveWindow(g_matches, S(8), S(8), pw - S(16), ph - S(52), TRUE);
        MoveWindow(g_matches_note, S(10), ph - S(38), pw - S(20), S(28), TRUE);
    }
    if (g_news) MoveWindow(g_news, S(8), S(8), pw - S(16), ph - S(16), TRUE);
    if (g_social) MoveWindow(g_social, S(8), S(8), pw - S(16), ph - S(16), TRUE);
    if (g_wl_list) {
        MoveWindow(g_wl_input, S(8), S(9), S(110), S(28), TRUE);
        MoveWindow(g_wl_add, S(126), S(9), S(62), S(28), TRUE);
        MoveWindow(g_wl_remove, S(196), S(9), S(72), S(28), TRUE);
        MoveWindow(g_wl_check, S(276), S(9), S(118), S(28), TRUE);
        MoveWindow(g_wl_buyonly, S(402), S(9), S(88), S(26), TRUE);
        MoveWindow(g_wl_hint, S(498), S(14), pw - S(508), S(20), TRUE);
        MoveWindow(g_wl_list, S(8), S(46), pw - S(16), ph - S(54), TRUE);
    }
    if (g_signals) {
        MoveWindow(g_sig_update, S(8), S(9), S(118), S(28), TRUE);
        MoveWindow(g_sig_paper, S(134), S(9), S(150), S(28), TRUE);
        MoveWindow(g_sig_remove, S(292), S(9), S(118), S(28), TRUE);
        MoveWindow(g_sig_hint, S(420), S(14), pw - S(430), S(20), TRUE);
        MoveWindow(g_signals, S(8), S(46), pw - S(16), ph - S(54), TRUE);
    }
    if (g_paper_list) {
        MoveWindow(g_paper_btn_add, S(8), S(9), S(140), S(28), TRUE);
        MoveWindow(g_paper_btn_update, S(156), S(9), S(118), S(28), TRUE);
        MoveWindow(g_paper_btn_remove, S(282), S(9), S(118), S(28), TRUE);
        MoveWindow(g_paper_summary, S(8), S(44), pw - S(16), S(20), TRUE);
        MoveWindow(g_paper_list, S(8), S(68), pw - S(16), ph - S(76), TRUE);
    }
    if (g_method) MoveWindow(g_method, S(8), S(8), pw - S(16), ph - S(16), TRUE);
}

LRESULT CALLBACK PageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, gBgBrush);
        return 1;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, cMuted);
        return (LRESULT)gBgBrush;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, cText);
        SetBkColor(dc, cCard);
        return (LRESULT)gCardBrush;
    }
    case WM_CTLCOLORBTN:
        return (LRESULT)gBgBrush;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
        if (d && (d->CtlType == ODT_BUTTON)) {
            draw_button(d);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        // Buttons on a tab page send their click to the page; pass it on.
        return SendMessageW(g_hwnd, msg, wp, lp);
    case WM_NOTIFY:
        // List clicks, header clicks and double-clicks also start at the page.
        return SendMessageW(g_hwnd, msg, wp, lp);
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK ChartProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        paint_chart(hwnd);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK HistProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        paint_hist(hwnd);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK KpiProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        paint_kpi(hwnd);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK TabBgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, gBgBrush);
        return 1;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                          DWORD_PTR command) {
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        PostMessageW(g_hwnd, WM_COMMAND, (WPARAM)command, 0);
        return 0;
    }
    if (msg == WM_CHAR && wp == VK_RETURN) return 0;
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void create_controls(HWND hwnd) {
    g_title = CreateWindowExW(0, L"STATIC", L"StockLens", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                              nullptr, g_inst, nullptr);
    g_subtitle = CreateWindowExW(0, L"STATIC", L"Past look-alike days, and what followed.",
                                 WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);

    g_save = CreateWindowExW(0, L"BUTTON", L"Save report", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                                          BS_OWNERDRAW,
                             0, 0, 0, 0, hwnd, (HMENU)ID_SAVE, g_inst, nullptr);
    EnableWindow(g_save, FALSE);
    g_theme = CreateWindowExW(0, L"BUTTON", L"Dark mode",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd,
                              (HMENU)ID_THEME, g_inst, nullptr);

    g_ticker_label = CreateWindowExW(0, L"STATIC", L"TICKER", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                     nullptr, g_inst, nullptr);
    g_ticker = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"AAPL",
                               WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_UPPERCASE, 0, 0, 0, 0, hwnd,
                               (HMENU)ID_TICKER, g_inst, nullptr);
    SendMessageW(g_ticker, EM_SETLIMITTEXT, 12, 0);
    SetWindowSubclass(g_ticker, EditProc, 1, (DWORD_PTR)ID_RUN);

    g_analyze = CreateWindowExW(0, L"BUTTON", L"Analyze",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd,
                                (HMENU)ID_RUN, g_inst, nullptr);
    g_stop = CreateWindowExW(0, L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                             0, 0, 0, 0, hwnd, (HMENU)ID_STOP, g_inst, nullptr);
    EnableWindow(g_stop, FALSE);

    g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP |
                                                       SS_ENDELLIPSIS,
                               0, 0, 0, 0, hwnd, (HMENU)ID_STATUS, g_inst, nullptr);

    g_progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
                                 WS_CHILD | WS_VISIBLE | PBS_MARQUEE, 0, 0, 0, 0, hwnd, nullptr, g_inst,
                                 nullptr);
    SendMessageW(g_progress, PBM_SETBARCOLOR, 0, (LPARAM)cAccent);
    SendMessageW(g_progress, PBM_SETBKCOLOR, 0, (LPARAM)cProgressBg);

    g_tabs = CreateWindowExW(WS_EX_CONTROLPARENT, WC_TABCONTROLW, nullptr,
                             WS_CHILD | WS_VISIBLE | TCS_FOCUSNEVER | TCS_OWNERDRAWFIXED, 0, 0, 0, 0,
                             hwnd, (HMENU)ID_TABS, g_inst, nullptr);
    SetWindowSubclass(g_tabs, TabBgProc, 3, 0);
    const wchar_t* names[kPageCount] = {L"Overview",  L"Past matches", L"News", L"Social",
                                        L"Watchlist", L"Signals",      L"Paper", L"Method"};
    for (int i = 0; i < kPageCount; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t*>(names[i]);
        TabCtrl_InsertItem(g_tabs, i, &item);
        g_pages[i] = CreateWindowExW(0, kPageClass, nullptr, WS_CHILD, 0, 0, 0, 0, hwnd, nullptr,
                                     g_inst, nullptr);
    }
    TabCtrl_SetItemSize(g_tabs, S(122), S(34));
    ShowWindow(g_pages[0], SW_SHOW);
    TabCtrl_SetCurSel(g_tabs, 0);

    g_kpi_hwnd = CreateWindowExW(0, kKpiClass, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, g_pages[0],
                                 nullptr, g_inst, nullptr);
    g_chart = CreateWindowExW(0, kChartClass, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, g_pages[0],
                              nullptr, g_inst, nullptr);
    g_hist_chart = CreateWindowExW(0, kHistClass, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, g_pages[0],
                                   (HMENU)(INT_PTR)ID_HIST, g_inst, nullptr);
    g_paper_add = CreateWindowExW(0, L"BUTTON", L"Add to paper portfolio",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                  g_pages[0], (HMENU)ID_PAPER_ADD, g_inst, nullptr);
    EnableWindow(g_paper_add, FALSE);
    g_overview = create_text_host(g_pages[0], ID_OVERVIEW);
    set_rich_text(g_overview, "Run a check to see the summary.", true);

    g_matches = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0,
                                0, g_pages[1], (HMENU)(INT_PTR)ID_MATCHES, g_inst, nullptr);
    setup_list(g_matches, {L"Date", L"Distance", L"News tone", L"Volume z", L"20d momentum", L"+1d",
                           L"+5d", L"+20d"},
               {100, 80, 90, 80, 110, 70, 70, 70});
    style_header(g_matches);
    g_matches_note = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                     0, 0, 0, 0, g_pages[1], (HMENU)ID_MATCHNOTE, g_inst, nullptr);

    g_news = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                             WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0, 0,
                             g_pages[2], (HMENU)(INT_PTR)ID_NEWS, g_inst, nullptr);
    setup_list(g_news, {L"Date", L"Source", L"Title", L"Site"}, {90, 90, 700, 160});
    style_header(g_news);

    g_social = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                               WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0,
                               0, g_pages[3], (HMENU)(INT_PTR)ID_SOCIAL, g_inst, nullptr);
    setup_list(g_social, {L"Date", L"Where", L"Tag", L"Text"}, {90, 120, 140, 700});
    style_header(g_social);

    g_wl_input = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_UPPERCASE, 0, 0, 0, 0,
                                 g_pages[4], (HMENU)ID_WL_INPUT, g_inst, nullptr);
    SendMessageW(g_wl_input, EM_SETLIMITTEXT, 12, 0);
    SetWindowSubclass(g_wl_input, EditProc, 2, (DWORD_PTR)ID_WL_ADD);
    g_wl_add = CreateWindowExW(0, L"BUTTON", L"Add",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, g_pages[4],
                               (HMENU)ID_WL_ADD, g_inst, nullptr);
    g_wl_remove = CreateWindowExW(0, L"BUTTON", L"Remove",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                  g_pages[4], (HMENU)ID_WL_REMOVE, g_inst, nullptr);
    g_wl_check = CreateWindowExW(0, L"BUTTON", L"Check watchlist",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                 g_pages[4], (HMENU)ID_WL_CHECK, g_inst, nullptr);
    g_wl_buyonly = CreateWindowExW(0, L"BUTTON", L"Buy only",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                   g_pages[4], (HMENU)ID_WL_BUYONLY, g_inst, nullptr);
    g_wl_hint = CreateWindowExW(0, L"STATIC", L"Double-click a row for a full check.",
                                WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, 0, 0, 0, 0, g_pages[4],
                                nullptr, g_inst, nullptr);
    g_wl_list = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0,
                                0, g_pages[4], (HMENU)(INT_PTR)ID_WL_LIST, g_inst, nullptr);
    setup_list(g_wl_list,
               {L"Ticker", L"Sector", L"Price", L"1d", L"20d", L"Model p", L"Verdict", L"Confidence",
                L"Note", L"State"},
               {65, 105, 80, 65, 70, 70, 100, 85, 95, 190});
    style_header(g_wl_list);

    g_sig_update = CreateWindowExW(0, L"BUTTON", L"Update results",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                   g_pages[5], (HMENU)ID_SIG_UPDATE, g_inst, nullptr);
    g_sig_paper = CreateWindowExW(0, L"BUTTON", L"Add selected to paper",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                  g_pages[5], (HMENU)ID_SIG_PAPER, g_inst, nullptr);
    g_sig_remove = CreateWindowExW(0, L"BUTTON", L"Remove selected",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                   g_pages[5], (HMENU)ID_SIG_REMOVE, g_inst, nullptr);
    g_sig_hint = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                 0, 0, 0, 0, g_pages[5], (HMENU)ID_SIG_HINT, g_inst, nullptr);
    g_signals = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0, 0,
                                g_pages[5], (HMENU)(INT_PTR)ID_SIG_LIST, g_inst, nullptr);
    setup_list(g_signals,
               {L"Date", L"Ticker", L"Verdict", L"Confidence", L"Score", L"Model p", L"Price",
                L"5-day result", L"SPY 5-day", L"Edge"},
               {90, 65, 95, 85, 55, 70, 80, 85, 85, 80});
    style_header(g_signals);

    g_paper_btn_add = CreateWindowExW(0, L"BUTTON", L"Add current ticker",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                      g_pages[6], (HMENU)ID_PAPER_BTN_ADD, g_inst, nullptr);
    g_paper_btn_update = CreateWindowExW(0, L"BUTTON", L"Update prices",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                         g_pages[6], (HMENU)ID_PAPER_BTN_UPDATE, g_inst, nullptr);
    g_paper_btn_remove = CreateWindowExW(0, L"BUTTON", L"Remove selected",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                         g_pages[6], (HMENU)ID_PAPER_BTN_REMOVE, g_inst, nullptr);
    g_paper_summary = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                      0, 0, 0, 0, g_pages[6], (HMENU)ID_PAPER_SUMMARY, g_inst, nullptr);
    g_paper_list = CreateWindowExW(0, WC_LISTVIEWW, nullptr,
                                   WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 0, 0, 0,
                                   0, g_pages[6], (HMENU)(INT_PTR)ID_PAPER_LIST, g_inst, nullptr);
    setup_list(g_paper_list,
               {L"Date", L"Ticker", L"Verdict", L"Entry", L"Now", L"Return", L"SPY return", L"Edge",
                L"Value of $1,000", L"Status"},
               {90, 65, 95, 75, 75, 75, 85, 80, 110, 120});
    style_header(g_paper_list);

    g_method = create_text_host(g_pages[7], ID_METHOD);
    set_rich_text(g_method, method_text(), false);

    g_footer = CreateWindowExW(0, L"STATIC",
                               L"F5 checks. Ctrl+S saves. Closing hides to the tray. Double-click a "
                               L"row to open it.",
                               WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, 0, 0, 0, 0, hwnd, nullptr, g_inst,
                               nullptr);

    HWND all[] = {g_title,    g_subtitle, g_save,   g_theme,        g_ticker_label, g_ticker,
                  g_analyze,  g_stop,     g_status, g_tabs,         g_footer,       g_matches,
                  g_matches_note,
                  g_news,     g_social,   g_wl_input, g_wl_add,     g_wl_remove, g_wl_check,
                  g_wl_buyonly, g_wl_list, g_wl_hint, g_overview,  g_hist_chart, g_paper_add,
                  g_sig_update, g_sig_paper, g_sig_remove, g_sig_hint, g_signals,
                  g_paper_btn_add, g_paper_btn_update, g_paper_btn_remove, g_paper_summary,
                  g_paper_list, g_method};
    for (HWND h : all)
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)gFont, TRUE);
    SendMessageW(g_title, WM_SETFONT, (WPARAM)gFontTitle, TRUE);
    SendMessageW(g_subtitle, WM_SETFONT, (WPARAM)gFontSub, TRUE);
    SendMessageW(g_ticker_label, WM_SETFONT, (WPARAM)gFontSmall, TRUE);
    SendMessageW(g_footer, WM_SETFONT, (WPARAM)gFontSmall, TRUE);
    SendMessageW(g_matches_note, WM_SETFONT, (WPARAM)gFontSmall, TRUE);
    SendMessageW(g_wl_hint, WM_SETFONT, (WPARAM)gFontSmall, TRUE);
    SendMessageW(g_sig_hint, WM_SETFONT, (WPARAM)gFontSmall, TRUE);
    SendMessageW(g_paper_summary, WM_SETFONT, (WPARAM)gFontSmall, TRUE);

    g_watch.push_back(WatchRow{"AAPL"});
    g_watch.push_back(WatchRow{"MSFT"});
    g_watch.push_back(WatchRow{"NVDA"});
    g_paper = load_paper();
    reset_kpi_defaults();
    refresh_signals();
    refresh_paper();
    refresh_watch();
    set_status("Enter a ticker and press Analyze. Closing the window hides StockLens to the tray.",
               cMuted);
}

void make_fonts() {
    auto mk = [](int pt, int weight, const wchar_t* face) {
        return CreateFontW(-MulDiv(pt, (int)g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    gFont = mk(10, FW_NORMAL, L"Segoe UI");
    gFontBold = mk(10, FW_SEMIBOLD, L"Segoe UI");
    gFontTitle = mk(20, FW_BOLD, L"Segoe UI");
    gFontSub = mk(9, FW_NORMAL, L"Segoe UI");
    gFontSmall = mk(8, FW_NORMAL, L"Segoe UI");
    gFontKpi = mk(17, FW_BOLD, L"Segoe UI");
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbar_msg && msg == g_taskbar_msg) {
        g_tray_added = false;
        tray_add(hwnd);
        return 0;
    }
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        make_fonts();
        create_controls(hwnd);
        layout_all(hwnd);
        return 0;

    case WM_SIZE:
        if (g_tabs) layout_all(hwnd);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        mm->ptMinTrackSize.x = S(1060);
        mm->ptMinTrackSize.y = S(700);
        return 0;
    }

    case WM_ERASEBKGND: {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, gBgBrush);
        return 1;
    }

    case WM_PAINT:
        paint_header(hwnd);
        return 0;

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        HWND ctl = (HWND)lp;
        SetBkMode(dc, TRANSPARENT);
        if (ctl == g_status) {
            SetTextColor(dc, g_status_color);
            return (LRESULT)gCardBrush;
        }
        if (ctl == g_title) {
            SetTextColor(dc, cText);
            return (LRESULT)gCardBrush;
        }
        if (ctl == g_subtitle || ctl == g_ticker_label) {
            SetTextColor(dc, cMuted);
            return (LRESULT)gCardBrush;
        }
        SetTextColor(dc, cMuted);
        return (LRESULT)gBgBrush;
    }

    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, cText);
        SetBkColor(dc, cCard);
        return (LRESULT)gCardBrush;
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
        if (d && d->CtlID == ID_TABS) {
            draw_tab(d);
            return TRUE;
        }
        if (d && d->CtlType == ODT_BUTTON) {
            draw_button(d);
            return TRUE;
        }
        return FALSE;
    }

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_RUN:
            start_full(hwnd, ticker_text());
            return 0;
        case ID_STOP:
            sl::request_stop();
            set_status("Stopping...", cMuted);
            return 0;
        case ID_SAVE:
            save_report();
            return 0;
        case ID_WL_ADD:
            add_watch_ticker();
            return 0;
        case ID_WL_REMOVE:
            remove_watch_ticker();
            return 0;
        case ID_WL_CHECK:
            check_watchlist();
            return 0;
        case ID_WL_BUYONLY:
            g_wl_filter_buy = !g_wl_filter_buy;
            if (g_wl_buyonly) InvalidateRect(g_wl_buyonly, nullptr, TRUE);
            refresh_watch();
            return 0;
        case ID_PAPER_ADD:
        case ID_PAPER_BTN_ADD:
            add_paper_from_result();
            return 0;
        case ID_PAPER_BTN_UPDATE:
            start_paper_update(hwnd);
            return 0;
        case ID_PAPER_BTN_REMOVE:
            remove_paper_position();
            return 0;
        case ID_SIG_UPDATE:
            start_signals_update(hwnd);
            return 0;
        case ID_SIG_PAPER:
            add_selected_signal_to_paper();
            return 0;
        case ID_SIG_REMOVE:
            remove_selected_signal();
            return 0;
        case ID_THEME:
            toggle_theme();
            return 0;
        case ID_TRAY_SHOW:
            show_from_tray(hwnd);
            return 0;
        case ID_TRAY_SCAN:
            g_scan_on.store(!g_scan_on.load());
            save_settings();
            tray_update_tip();
            if (g_scan_on.load() && g_scan_wake) SetEvent(g_scan_wake);
            return 0;
        case ID_TRAY_CHECKNOW:
            if (g_hidden.load()) {
                g_scan_now.store(true);
                if (g_scan_wake) SetEvent(g_scan_wake);
            } else if (!g_busy) {
                check_watchlist();
            }
            return 0;
        case ID_TRAY_EXIT:
            request_exit(hwnd);
            return 0;
        default:
            break;
        }
        return 0;

    case WM_NOTIFY: {
        NMHDR* nh = (NMHDR*)lp;
        if (nh->idFrom == ID_TABS && nh->code == TCN_SELCHANGE) {
            show_page(TabCtrl_GetCurSel(g_tabs));
            InvalidateRect(g_tabs, nullptr, TRUE);
            return 0;
        }
        if (nh->code == LVN_COLUMNCLICK && nh->idFrom == ID_WL_LIST) {
            NMLISTVIEW* nv = (NMLISTVIEW*)lp;
            const int col = nv->iSubItem;
            if (g_wl_sort_col == col) {
                g_wl_sort_desc = !g_wl_sort_desc;
            } else {
                g_wl_sort_col = col;
                // Text columns start A-Z; numbers and verdicts start high first.
                g_wl_sort_desc = !(col == 0 || col == 1 || col == 8 || col == 9);
            }
            refresh_watch();
            return 0;
        }
        if (nh->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                cd->clrTextBk = (cd->nmcd.dwItemSpec % 2) ? cRowAlt : cCard;
                cd->clrText = cText;
                return CDRF_NEWFONT;
            }
            return CDRF_DODEFAULT;
        }
        if (nh->code == NM_DBLCLK) {
            NMITEMACTIVATE* ia = (NMITEMACTIVATE*)lp;
            if (nh->idFrom == ID_NEWS) {
                if (ia->iItem >= 0 && ia->iItem < (int)g_news_list.size())
                    open_url(g_news_list[(size_t)ia->iItem].url);
            } else if (nh->idFrom == ID_SOCIAL) {
                if (ia->iItem >= 0 && ia->iItem < (int)g_social_urls.size())
                    open_url(g_social_urls[(size_t)ia->iItem]);
            } else if (nh->idFrom == ID_WL_LIST) {
                if (ia->iItem >= 0 && ia->iItem < (int)g_wl_view.size()) {
                    const size_t idx = g_wl_view[(size_t)ia->iItem];
                    if (idx < g_watch.size()) start_full(hwnd, g_watch[idx].ticker);
                }
            } else if (nh->idFrom == ID_SIG_LIST) {
                if (ia->iItem >= 0 && ia->iItem < (int)g_sig_view.size()) {
                    const size_t idx = g_sig_view[(size_t)ia->iItem];
                    if (idx < g_signals_data.size())
                        start_full(hwnd, g_signals_data[idx].ticker);
                }
            }
        }
        return 0;
    }

    case WM_APP_PROGRESS_MSG: {
        std::string* s = (std::string*)lp;
        if (s) {
            set_status(*s, cAccent);
            delete s;
        }
        return 0;
    }

    case WM_APP_DONE_MSG: {
        DonePayload* p = (DonePayload*)lp;
        if (p) {
            show_result(p);
            delete p;
        }
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;
    }

    case WM_APP_ERROR_MSG: {
        std::string* s = (std::string*)lp;
        std::string text = s ? *s : "Unknown error.";
        delete s;
        set_busy(false);
        set_status("Check failed.", cRed);
        std::wstring shown = wstr(text);
        if (shown.size() > 700) shown = shown.substr(0, 700) + L"...";
        if (g_hidden.load()) {
            tray_notify(L"StockLens check failed", shown);
        } else {
            MessageBoxW(hwnd, shown.c_str(), L"StockLens could not finish", MB_OK | MB_ICONERROR);
        }
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;
    }

    case WM_APP_WATCHROW_MSG: {
        WatchPayload* p = (WatchPayload*)lp;
        if (p) {
            bool found = false;
            for (auto& row : g_watch) {
                if (row.ticker == p->row.ticker) {
                    row = p->row;
                    found = true;
                }
            }
            if (!found) g_watch.push_back(p->row);
            delete p;
            refresh_watch();
        }
        return 0;
    }

    case WM_APP_WATCHDONE_MSG:
        set_busy(false);
        set_status("Watchlist check finished. Double-click a row for a full check.", cGreen);
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;

    case WM_APP_STOPPED_MSG:
        set_busy(false);
        set_status("Stopped.", cMuted);
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;

    case WM_APP_ALERT_MSG: {
        AlertPayload* p = (AlertPayload*)lp;
        if (p) {
            g_alert_ticker = p->ticker;
            tray_notify(wstr(p->title), wstr(p->detail));
            for (auto& row : g_watch) {
                if (row.ticker == p->ticker) row.state = p->state;
            }
            refresh_watch();
            refresh_signals();
            if (!g_hidden.load()) set_status("Signal for " + p->ticker + ": " + p->detail, cGreen);
            delete p;
        }
        return 0;
    }

    case WM_APP_SIGDONE_MSG: {
        std::string* s = (std::string*)lp;
        const std::string text = s ? *s : "Signal update finished.";
        delete s;
        set_busy(false);
        refresh_signals();
        set_status(text, cGreen);
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;
    }

    case WM_APP_PAPERDONE_MSG: {
        PaperDonePayload* p = (PaperDonePayload*)lp;
        if (p) {
            g_paper = p->positions;
            save_paper();
            refresh_paper();
            set_busy(false);
            set_status(p->message, p->ok ? cGreen : cRed);
            delete p;
        } else {
            set_busy(false);
        }
        if (g_close_pending) DestroyWindow(hwnd);
        return 0;
    }

    case WM_APP_TRAY_MSG: {
        const UINT ev = (UINT)lp;
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK || ev == NIN_BALLOONUSERCLICK) {
            show_from_tray(hwnd);
            if (!g_alert_ticker.empty()) {
                SetWindowTextW(g_ticker, wstr(g_alert_ticker).c_str());
                g_alert_ticker.clear();
            }
        } else if (ev == WM_RBUTTONUP) {
            show_tray_menu(hwnd);
        }
        return 0;
    }

    case WM_CLOSE:
        if (!g_quit) {
            hide_to_tray(hwnd);
            return 0;
        }
        if (g_busy) {
            g_close_pending = true;
            sl::request_stop();
            set_status("Stopping...", cMuted);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        g_scan_exit.store(true);
        if (g_scan_wake) SetEvent(g_scan_wake);
        if (g_tray_added) {
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            g_tray_added = false;
        }
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// ---------------------------------------------------------------------------
// CLI mode
// ---------------------------------------------------------------------------

HANDLE g_cli_out = INVALID_HANDLE_VALUE;

void cli_print(const std::string& s) {
    if (g_cli_out == INVALID_HANDLE_VALUE || g_cli_out == nullptr) return;
    DWORD wrote = 0;
    WriteFile(g_cli_out, s.data(), (DWORD)s.size(), &wrote, nullptr);
}

void init_cli_output() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            h = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                            nullptr);
        }
    }
    g_cli_out = h;
    SetConsoleOutputCP(CP_UTF8);
}

bool write_bytes(const std::string& path, const std::string& data) {
    FILE* f = _wfopen(wstr(path).c_str(), L"wb");
    if (!f) return false;
    size_t wrote = fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return wrote == data.size();
}

sl::Result run_analysis(const sl::CollectResult& c) {
    return sl::analyze(c.ticker, c.name, c.prices, c.news_daily, c.headlines, c.reddit, c.stocktwits,
                       c.benchmark, c.sector_block, c.earnings);
}

int cli_selftest(const std::string& ticker) {
    cli_print("Selftest for " + ticker + "\n");
    try {
        sl::CollectResult c = sl::collect(
            ticker, [](const std::string& m) { cli_print("  " + m + "\n"); }, false);
        sl::Result r = run_analysis(c);
        std::string rep = sl::render_report(r, c);

        cli_print("  name: " + r.name + "\n");
        if (!c.prices.empty())
            cli_print("  price bars: " + std::to_string(c.prices.size()) + " (last " +
                      sl::fmt_fixed(c.prices.back().close, 2) + " on " + c.prices.back().date + ")\n");
        cli_print("  news tone days: " + std::to_string(c.news_daily.size()) + "\n");
        cli_print("  SPY: " + std::to_string(c.benchmark.size()) + " days\n");
        if (c.sector_block.ok) {
            std::string line = "  sector: " + c.sector_block.ticker;
            if (c.sector_block.sic) line += " for SEC code " + std::to_string(*c.sector_block.sic);
            if (c.sector_block.corr) line += ", fit " + sl::fmt_fixed(*c.sector_block.corr, 2);
            cli_print(line + "\n");
        } else {
            cli_print("  sector: none\n");
        }
        cli_print("  SEC result filings: " + std::to_string(c.earnings.size()) + "\n");
        if (r.earnings_next_est) {
            std::string line = "  next earnings estimate: " + *r.earnings_next_est;
            if (r.earnings_days_away) {
                line += " (" + std::to_string(*r.earnings_days_away) + " days away";
                if (r.earnings_soon) line += ", inside the 7-day caution window";
                line += ")";
            }
            cli_print(line + "\n");
        }
        if (!r.verdict_history.empty())
            cli_print("  verdict history: " + std::to_string(r.verdict_history.size()) +
                      " days, last " + sl::fmt_fixed(r.verdict_history.back().p * 100.0, 1) +
                      "% " + r.verdict_history.back().label + "\n");
        cli_print("  matches: " + std::to_string(r.analog_count) + " (" +
                  std::to_string(r.earnings_blocked) + " days skipped near filings)\n");
        cli_print("  verdict: " + r.label + " / " + r.confidence + " / tilt " +
                  sl::fmt_signed(r.tilt, 2) + "\n");
        cli_print("  trained model: " +
                  (r.model_ok ? sl::fmt_fixed(r.model_score * 100.0, 2) +
                                    "% chance to beat SPY in 5 days"
                              : std::string("not available")) + "\n");
        cli_print("  shuffle p: " + (r.edge_p ? sl::fmt_fixed(*r.edge_p, 2) : std::string("n/a")) + "\n");
        cli_print("  report: " + std::to_string(rep.size()) + " characters\n");

        bool ok = c.prices.size() >= 60 && !r.as_of.empty() && rep.size() > 500;
        cli_print(ok ? "SELFTEST OK\n" : "SELFTEST FAILED\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        cli_print(std::string("FAILED: ") + e.what() + "\n");
        return 1;
    }
}

int cli_report(const std::string& ticker, const std::string& out) {
    try {
        cli_print("Reading " + ticker + "...\n");
        sl::CollectResult c = sl::collect(
            ticker, [](const std::string& m) { cli_print("  " + m + "\n"); }, false);
        sl::Result r = run_analysis(c);
        std::string rep = sl::render_report(r, c);
        std::string path = out;
        if (path.empty())
            path = "StockLens_" + safe_ticker(r.ticker) + "_" + r.as_of + ".md";
        if (!write_bytes(path, rep)) {
            cli_print("Could not write " + path + "\n");
            return 1;
        }
        cli_print("Wrote " + path + " (" + std::to_string(rep.size()) + " characters)\n");
        return 0;
    } catch (const std::exception& e) {
        cli_print(std::string("FAILED: ") + e.what() + "\n");
        return 1;
    }
}

int cli_scan(const std::vector<std::string>& tickers) {
    sl::set_fast_mode(true);
    for (size_t i = 0; i < tickers.size(); ++i) {
        const std::string& t = tickers[i];
        sl::reset_stop();
        try {
            cli_print("Scanning " + t + "...\n");
            sl::CollectResult c = sl::collect(t, [](const std::string&) {}, true);
            sl::Result r = sl::analyze(t, c.name, c.prices, c.news_daily, {}, {}, {}, c.benchmark,
                                       c.sector_block, c.earnings);
            sl::Signal sig = sl::signal_for(r);
            cli_print("  " + t + ": " + r.label + " / " + r.confidence + ", model p " +
                      sl::fmt_fixed(r.model_score, 3) + ", score " + sl::fmt_fixed(sig.score, 0) +
                      "/100 -> " + (sig.fire ? "ALERT" : "no alert") + "\n");
            if (!sig.detail.empty()) cli_print("  " + sig.detail + "\n");
            if (sig.fire) {
                sl::SignalLogEntry e;
                e.unix = (long long)std::time(nullptr);
                e.date = r.as_of;
                e.ticker = t;
                e.label = r.label;
                e.confidence = r.confidence;
                e.score = sig.score;
                e.model_p = r.model_score;
                e.price = r.price;
                e.source = "cli";
                append_signal_entry(e);
            }
        } catch (const std::exception& e) {
            cli_print("  " + t + ": failed - " + e.what() + "\n");
        }
        if (i + 1 < tickers.size()) Sleep(2000);
    }
    return 0;
}

void cli_usage() {
    cli_print(
        "StockLens - look at past days that looked like today.\n\n"
        "Usage:\n"
        "  StockLens.exe                              open the window\n"
        "  StockLens.exe --report TICKER [--out FILE] write a report\n"
        "  StockLens.exe --selftest [TICKER]          read one ticker and check the pipeline\n"
        "  StockLens.exe --scan [T1,T2,...]           run the silent-scan alert rule on tickers\n"
        "  StockLens.exe --fetch-history T1,T2        save 10-year prices and volume\n"
        "  StockLens.exe --fetch-tone T1,T2           save cached news tone\n"
        "  StockLens.exe --simulate                   train the model and run walk-forward tests\n"
        "  StockLens.exe --train-loop --hours 15       long training search with its own clock\n"
        "  StockLens.exe --help                       show this text\n\n"
        "Data comes from free public sources: Yahoo Finance, GDELT, SEC EDGAR,\n"
        "Reddit archives and StockTwits. Not financial advice.\n");
}

int run_cli(const std::vector<std::string>& args) {
    init_cli_output();
    if (args.empty()) return 0;
    const std::string& a = args[0];
    if (a == "--help" || a == "-h") {
        cli_usage();
        return 0;
    }
    if (a == "--selftest") {
        std::string t = args.size() > 1 ? args[1] : "AAPL";
        t = sl::to_upper(sl::trim(t));
        if (!valid_ticker(t)) {
            cli_print("Enter a ticker such as AAPL, MSFT or TSLA.\n");
            return 2;
        }
        sl::reset_stop();
        return cli_selftest(t);
    }
    if (a == "--report") {
        if (args.size() < 2) {
            cli_usage();
            return 2;
        }
        std::string t = sl::to_upper(sl::trim(args[1]));
        if (!valid_ticker(t)) {
            cli_print("Enter a ticker such as AAPL, MSFT or TSLA.\n");
            return 2;
        }
        std::string out;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--out") {
                if (i + 1 >= args.size()) {
                    cli_print("--out needs a file path.\n");
                    return 2;
                }
                out = args[i + 1];
                ++i;
            }
        }
        sl::reset_stop();
        return cli_report(t, out);
    }
    if (a == "--fetch-history") return sl::cli_fetch_history(args);
    if (a == "--fetch-tone") return sl::cli_fetch_tone(args);
    if (a == "--simulate") return sl::cli_simulate(args);
    if (a == "--train-loop") return sl::cli_train_loop(args);
    if (a == "--scan") {
        std::vector<std::string> tickers;
        if (args.size() > 1) {
            const std::string& list = args[1];
            size_t pos = 0;
            while (pos <= list.size()) {
                size_t comma = list.find(',', pos);
                if (comma == std::string::npos) comma = list.size();
                std::string t = sl::to_upper(sl::trim(list.substr(pos, comma - pos)));
                if (!t.empty()) tickers.push_back(t);
                pos = comma + 1;
            }
        } else {
            tickers = {"AAPL", "MSFT", "NVDA"};
        }
        for (const auto& t : tickers) {
            if (!valid_ticker(t)) {
                cli_print("Enter a ticker such as AAPL, MSFT or TSLA.\n");
                return 2;
            }
        }
        return cli_scan(tickers);
    }
    cli_usage();
    return 2;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g_inst = inst;

    std::vector<std::string> args;
    int argc = 0;
    LPWSTR* raw = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (raw) {
        for (int i = 1; i < argc; ++i) args.push_back(nstr(raw[i]));
        LocalFree(raw);
    }
    if (!args.empty()) return run_cli(args);

    SetProcessDPIAware();
    HDC dc = GetDC(nullptr);
    if (dc) {
        g_dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
    }
    if (g_dpi == 0) g_dpi = 96;

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS |
                ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    g_rich = LoadLibraryW(L"Msftedit.dll") != nullptr;

    load_settings();
    set_theme_colors(g_dark);
    recreate_brushes();
    g_taskbar_msg = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = gBgBrush;
    wc.lpszClassName = kAppClass;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(101));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);

    WNDCLASSEXW pc{};
    pc.cbSize = sizeof(pc);
    pc.lpfnWndProc = PageProc;
    pc.hInstance = inst;
    pc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    pc.hbrBackground = gBgBrush;
    pc.lpszClassName = kPageClass;
    RegisterClassExW(&pc);

    WNDCLASSEXW cc{};
    cc.cbSize = sizeof(cc);
    cc.lpfnWndProc = ChartProc;
    cc.hInstance = inst;
    cc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    cc.hbrBackground = gBgBrush;
    cc.lpszClassName = kChartClass;
    RegisterClassExW(&cc);

    WNDCLASSEXW kc{};
    kc.cbSize = sizeof(kc);
    kc.lpfnWndProc = KpiProc;
    kc.hInstance = inst;
    kc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    kc.hbrBackground = gBgBrush;
    kc.lpszClassName = kKpiClass;
    RegisterClassExW(&kc);

    WNDCLASSEXW hc{};
    hc.cbSize = sizeof(hc);
    hc.lpfnWndProc = HistProc;
    hc.hInstance = inst;
    hc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    hc.hbrBackground = gBgBrush;
    hc.lpszClassName = kHistClass;
    RegisterClassExW(&hc);

    RECT rc{0, 0, S(1240), S(820)};
    AdjustWindowRectEx(&rc, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE, 0);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (w > sw - S(40)) w = sw - S(40);
    if (h > sh - S(80)) h = sh - S(80);

    HWND hwnd = CreateWindowExW(0, kAppClass, L"StockLens",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, (sw - w) / 2, (sh - h) / 2, w, h,
                                nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    g_scan_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    tray_add(hwnd);
    g_scanner = std::thread(run_scanner);

    ACCEL accel[2] = {};
    accel[0].fVirt = FVIRTKEY;
    accel[0].key = VK_F5;
    accel[0].cmd = ID_RUN;
    accel[1].fVirt = FVIRTKEY | FCONTROL;
    accel[1].key = 'S';
    accel[1].cmd = ID_SAVE;
    HACCEL table = CreateAcceleratorTableW(accel, 2);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!TranslateAcceleratorW(hwnd, table, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (table) DestroyAcceleratorTable(table);
    g_scan_exit.store(true);
    if (g_scan_wake) SetEvent(g_scan_wake);
    sl::request_stop();
    if (g_scanner.joinable()) g_scanner.join();
    return (int)msg.wParam;
}
