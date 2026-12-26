// Windows only. Starts an app, drags from a point in its window onto a drop target owned by this
// program using real mouse input, and checks that a file that exists arrives.
//   DragTest <seconds to wait> <x> <y> <exe> [arguments]     x, y: where to press, in client pixels
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <cstdio>
#include <cstdlib>
#include <string>

static std::wstring dropped;
static bool entered = false;

struct Target final : IDropTarget
{
    virtual ~Target() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
    {
        if (id == IID_IUnknown || id == IID_IDropTarget) { *out = this; return S_OK; }
        *out = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override  { return 2; }     // lives as long as the program
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE DragEnter (IDataObject*, DWORD, POINTL, DWORD* e) override { entered = true; *e = DROPEFFECT_COPY; return S_OK; }
    HRESULT STDMETHODCALLTYPE DragOver (DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; return S_OK; }
    HRESULT STDMETHODCALLTYPE DragLeave() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Drop (IDataObject* data, DWORD, POINTL, DWORD* e) override
    {
        FORMATETC f { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM m {};
        if (data->GetData (&f, &m) == S_OK)
        {
            wchar_t path[1024] {};
            DragQueryFileW (static_cast<HDROP> (m.hGlobal), 0, path, 1024);
            dropped = path;
            ReleaseStgMedium (&m);
        }
        *e = DROPEFFECT_COPY;
        return S_OK;
    }
};

// Waits while keeping our own window alive, since drops arrive as messages.
static void wait (DWORD ms)
{
    for (const auto end = GetTickCount64() + ms; GetTickCount64() < end;)
    {
        MSG m;
        while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); }
        Sleep (5);
    }
}

static void mouse (DWORD flags) { INPUT i {}; i.type = INPUT_MOUSE; i.mi.dwFlags = flags; SendInput (1, &i, sizeof (i)); }
static void moveTo (POINT p)    { SetCursorPos (p.x, p.y); mouse (MOUSEEVENTF_MOVE); }

struct Find { DWORD process; HWND window; };
static BOOL CALLBACK match (HWND w, LPARAM p)
{
    auto& f = *reinterpret_cast<Find*> (p);
    DWORD id = 0; GetWindowThreadProcessId (w, &id);
    if (id == f.process && IsWindowVisible (w) && GetWindowTextLengthW (w) > 0) { f.window = w; return FALSE; }
    return TRUE;
}

int wmain (int argc, wchar_t** argv)
{
    if (argc < 5) { std::puts ("DragTest <seconds> <x> <y> <exe> [arguments]"); return 2; }
    OleInitialize (nullptr);

    WNDCLASSW c {};
    c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = L"DragTestTarget";
    RegisterClassW (&c);
    const HWND target = CreateWindowExW (WS_EX_TOPMOST | WS_EX_NOACTIVATE, c.lpszClassName, L"Target", WS_POPUP | WS_VISIBLE, 620, 420, 200, 160, nullptr, nullptr, c.hInstance, nullptr);
    static Target drop;
    RegisterDragDrop (target, &drop);

    std::wstring command = L"\"" + std::wstring (argv[4]) + L"\"";
    for (int i = 5; i < argc; ++i)
    {
        const std::wstring a (argv[i]);
        command += a.find (L' ') == a.npos ? L" " + a : L" \"" + a + L"\"";
    }
    STARTUPINFOW si {}; si.cb = sizeof (si);
    PROCESS_INFORMATION pi {};
    if (! CreateProcessW (nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::puts ("Could not start the app"); return 1; }

    Find f { pi.dwProcessId, nullptr };
    for (int i = 0; i < 300 && f.window == nullptr; ++i) { wait (100); EnumWindows (match, reinterpret_cast<LPARAM> (&f)); }
    int result = 1;
    if (f.window == nullptr) std::puts ("No window");
    else
    {
        SetWindowPos (f.window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
        wait ((DWORD) _wtoi (argv[1]) * 1000);
        POINT from { _wtoi (argv[2]), _wtoi (argv[3]) };
        ClientToScreen (f.window, &from);
        const POINT to { 720, 500 };

        // Once to select and preview the row, then the drag itself.
        moveTo (from); wait (200); mouse (MOUSEEVENTF_LEFTDOWN); wait (100); mouse (MOUSEEVENTF_LEFTUP); wait (1200);
        mouse (MOUSEEVENTF_LEFTDOWN); wait (200);
        for (int i = 1; i <= 20; ++i) { moveTo ({ from.x + (to.x - from.x) * i / 20, from.y + (to.y - from.y) * i / 20 }); wait (40); }
        wait (400); mouse (MOUSEEVENTF_LEFTUP); wait (1500);

        const bool exists = ! dropped.empty() && GetFileAttributesW (dropped.c_str()) != INVALID_FILE_ATTRIBUTES;
        std::printf ("Reached the target: %s. Dropped: \"%ls\" (%s)\n", entered ? "yes" : "no", dropped.c_str(), exists ? "file exists" : "no file");
        result = exists ? 0 : 1;
        PostMessageW (f.window, WM_CLOSE, 0, 0);
    }
    if (WaitForSingleObject (pi.hProcess, 12000) != WAIT_OBJECT_0) TerminateProcess (pi.hProcess, 1);
    RevokeDragDrop (target);
    OleUninitialize();
    return result;
}
