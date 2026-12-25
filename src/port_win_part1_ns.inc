// ==================== WINDOWS PORT 2.7.0, PART 1: NAMESPACE-SCOPE HELPERS ====================
// Included by browser_ui_windows.cpp inside the anonymous namespace, before `struct BrowserApp::Impl`. The members that use
// these helpers are in port_win_part1.inc (included inside Impl). Names starting with p1_ belong to this part only.

// Timers on the main window (the tab bar has its own ids; values stay clear of kEngineTimer = 1 and kIconFetchTimer = 2).
constexpr UINT_PTR kP1RecoveryTimer = 41;  // [life] B92: keep the crash-recovery lock in step with the open tabs (20 s)
constexpr UINT_PTR kP1AutosaveTimer = 42;  // [data] A59: crash-safe autosave of the open tabs (60 s)
constexpr UINT_PTR kP1SaverTimer = 43;     // [life] memory saver: unload idle background tabs (60 s)

// [life] B92: crash recovery needs "is this process still running" and "when did it start". The start time is the creation time
// of the process (FILETIME, 100 ns ticks since 1601); Linux stores /proc ticks, the value is only compared with itself.
inline bool p1_pid_exists(long long pid) {
    if (pid <= 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED;  // exists, but belongs to someone else
    DWORD code = 0;
    const bool alive_now = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive_now;
}
inline long long p1_proc_start(long long pid) {
    if (pid <= 0) return -1;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h) return -1;
    FILETIME created{}, exited{}, kernel{}, user{};
    long long out = -1;
    if (GetProcessTimes(h, &created, &exited, &kernel, &user))
        out = static_cast<long long>((static_cast<unsigned long long>(created.dwHighDateTime) << 32) | created.dwLowDateTime);
    CloseHandle(h);
    return out;
}

// [gaps] A77 / [data] A49: one modal question with Cancel as the default and one action. Linux shows its own two-button dialog; the
// Windows message box has fixed button names, so the action is named in the text and the buttons are OK / Cancel.
// true = the user confirmed. One question at a time.
inline bool p1_confirm(HWND owner, const std::string& title, const std::string& text, const std::string& action) {
    static bool asking = false;
    if (asking) return false;
    asking = true;
    const std::wstring body = to_wide(text) + L"\n\nOK: " + to_wide(action) + L"\nCancel: keep things as they are";
    const int answer = MessageBoxW(owner, body.c_str(), to_wide(title).c_str(), MB_OKCANCEL | MB_DEFBUTTON2 | MB_ICONQUESTION | MB_APPLMODAL);
    asking = false;
    return answer == IDOK;
}

// Decodes the JSON string ExecuteScript answers with (a script that returns a string): "\"abc\\n\"" -> abc<newline>.
// Anything else (null, a number, an object) gives has=false.
inline bool p1_json_text(const std::wstring& json, std::string& out) {
    out.clear();
    if (json.size() < 2 || json.front() != L'"' || json.back() != L'"') return false;
    std::wstring w;
    for (size_t i = 1; i + 1 < json.size(); ++i) {
        const wchar_t c = json[i];
        if (c != L'\\' || i + 2 >= json.size()) { w.push_back(c); continue; }
        const wchar_t n = json[++i];
        switch (n) {
            case L'n': w.push_back(L'\n'); break;
            case L'r': w.push_back(L'\r'); break;
            case L't': w.push_back(L'\t'); break;
            case L'b': w.push_back(L'\b'); break;
            case L'f': w.push_back(L'\f'); break;
            case L'u': {
                if (i + 4 < json.size()) {
                    unsigned v = 0;
                    bool ok = true;
                    for (int k = 1; k <= 4; ++k) {
                        const wchar_t h = json[i + static_cast<size_t>(k)];
                        v <<= 4;
                        if (h >= L'0' && h <= L'9') v |= static_cast<unsigned>(h - L'0');
                        else if (h >= L'a' && h <= L'f') v |= static_cast<unsigned>(h - L'a' + 10);
                        else if (h >= L'A' && h <= L'F') v |= static_cast<unsigned>(h - L'A' + 10);
                        else ok = false;
                    }
                    if (ok) { w.push_back(static_cast<wchar_t>(v)); i += 4; }
                }
                break;
            }
            default: w.push_back(n); break;  // \" \\ \/
        }
    }
    out = to_utf8(w);
    return true;
}

// [tabs] A96: a link or text dropped on the tab strip (OLE drag and drop). `on_drop` gets the screen point and the text (an address
// from "UniformResourceLocatorW" if the source offers one, else plain Unicode text; at most uitabs::kDropInputMaxBytes are read).
class P1DropTarget : public IDropTarget {
public:
    P1DropTarget(std::function<void(POINT, const std::string&)> on_drop) : on_drop_(std::move(on_drop)) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) { *out = static_cast<IDropTarget*>(this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG n = static_cast<ULONG>(InterlockedDecrement(&refs_));
        if (n == 0) delete this;
        return n;
    }
    STDMETHODIMP DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        ok_ = data && !read_text(data).empty();
        if (effect) *effect = ok_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD* effect) override {
        if (effect) *effect = ok_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    STDMETHODIMP DragLeave() override { ok_ = false; return S_OK; }
    STDMETHODIMP Drop(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override {
        if (effect) *effect = DROPEFFECT_NONE;
        const std::string text = data ? read_text(data) : std::string();
        ok_ = false;
        if (text.empty()) return S_OK;
        if (effect) *effect = DROPEFFECT_COPY;
        if (on_drop_) on_drop_(POINT{pt.x, pt.y}, text);
        return S_OK;
    }

private:
    static std::string read_text(IDataObject* data) {
        static const CLIPFORMAT url_fmt = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"UniformResourceLocatorW"));
        for (const CLIPFORMAT fmt : {url_fmt, static_cast<CLIPFORMAT>(CF_UNICODETEXT)}) {
            if (fmt == 0) continue;
            FORMATETC fe{fmt, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM sm{};
            if (FAILED(data->GetData(&fe, &sm))) continue;
            std::string out;
            if (sm.tymed == TYMED_HGLOBAL && sm.hGlobal) {
                const SIZE_T bytes = GlobalSize(sm.hGlobal);
                const auto* w = static_cast<const wchar_t*>(GlobalLock(sm.hGlobal));
                if (w) {
                    size_t n = 0;
                    const size_t max_chars = std::min<size_t>(bytes / sizeof(wchar_t), uitabs::kDropInputMaxBytes);
                    while (n < max_chars && w[n]) ++n;
                    out = to_utf8(std::wstring(w, n));
                    GlobalUnlock(sm.hGlobal);
                }
            }
            ReleaseStgMedium(&sm);
            if (!out.empty()) return out;
        }
        return std::string();
    }
    std::function<void(POINT, const std::string&)> on_drop_;
    LONG refs_ = 1;
    bool ok_ = false;
};

#include "port_win_part1_stubs_ns.inc"  // PART 0 STUBS: delete this line when part 0 is merged
