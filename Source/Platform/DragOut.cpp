#include "DragOut.h"
#include <shlobj.h>
#include <cstring>
#include <new>

namespace dragout
{
namespace
{
    template <typename Iface>
    class ComBase : public Iface
    {
    public:
        virtual ~ComBase() = default;
        ULONG STDMETHODCALLTYPE AddRef() override   { return (ULONG) InterlockedIncrement (&refs); }
        ULONG STDMETHODCALLTYPE Release() override
        {
            const auto n = InterlockedDecrement (&refs);
            if (n == 0) delete this;
            return (ULONG) n;
        }
        HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
        {
            if (out == nullptr) return E_POINTER;
            if (id == IID_IUnknown || id == __uuidof (Iface))
            {
                *out = static_cast<Iface*> (this);
                AddRef();
                return S_OK;
            }
            *out = nullptr;
            return E_NOINTERFACE;
        }
    private:
        LONG refs = 1;
    };

    class DropSource final : public ComBase<IDropSource>
    {
    public:
        HRESULT STDMETHODCALLTYPE QueryContinueDrag (BOOL escape, DWORD keys) override
        {
            if (escape || (keys & MK_RBUTTON)) return DRAGDROP_S_CANCEL;
            return (keys & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP;
        }
        HRESULT STDMETHODCALLTYPE GiveFeedback (DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
    };

    // Builds a CF_HDROP block: header, then null-separated wide paths, then an extra null.
    HGLOBAL makeDropList (const std::vector<std::wstring>& paths)
    {
        size_t chars = 1;
        for (auto& p : paths) chars += p.size() + 1;

        auto mem = GlobalAlloc (GHND, sizeof (DROPFILES) + chars * sizeof (wchar_t));
        if (mem == nullptr) return nullptr;

        auto* head = static_cast<DROPFILES*> (GlobalLock (mem));
        head->pFiles = sizeof (DROPFILES);
        head->fWide = TRUE;
        auto* dst = reinterpret_cast<wchar_t*> (head + 1);
        for (auto& p : paths)
        {
            std::memcpy (dst, p.c_str(), (p.size() + 1) * sizeof (wchar_t));
            dst += p.size() + 1;
        }
        GlobalUnlock (mem);
        return mem;
    }

    class FileListData final : public ComBase<IDataObject>
    {
    public:
        explicit FileListData (std::vector<std::wstring> p) : paths (std::move (p)) {}

        HRESULT STDMETHODCALLTYPE GetData (FORMATETC* f, STGMEDIUM* m) override
        {
            if (m == nullptr) return E_POINTER;
            if (auto hr = QueryGetData (f); hr != S_OK) return hr;
            *m = {};
            m->hGlobal = makeDropList (paths);
            if (m->hGlobal == nullptr) return E_OUTOFMEMORY;
            m->tymed = TYMED_HGLOBAL;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE QueryGetData (FORMATETC* f) override
        {
            if (f == nullptr) return E_POINTER;
            if (f->cfFormat != CF_HDROP) return DV_E_FORMATETC;
            if (! (f->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
            return f->dwAspect == DVASPECT_CONTENT ? S_OK : DV_E_DVASPECT;
        }
        HRESULT STDMETHODCALLTYPE EnumFormatEtc (DWORD dir, IEnumFORMATETC** out) override
        {
            if (out == nullptr) return E_POINTER;
            *out = nullptr;
            if (dir != DATADIR_GET) return E_NOTIMPL;
            FORMATETC f { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
            return SHCreateStdEnumFmtEtc (1, &f, out);
        }
        HRESULT STDMETHODCALLTYPE GetDataHere (FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc (FORMATETC*, FORMATETC* o) override
        {
            if (o != nullptr) o->ptd = nullptr;
            return E_NOTIMPL;
        }
        HRESULT STDMETHODCALLTYPE SetData (FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE DAdvise (FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE DUnadvise (DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
        HRESULT STDMETHODCALLTYPE EnumDAdvise (IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

    private:
        std::vector<std::wstring> paths;
    };

    // Asks the shell for its data object. All files must share one parent folder.
    HRESULT makeExplorerData (HWND owner, const std::vector<std::wstring>& paths, IDataObject** out)
    {
        std::vector<PIDLIST_ABSOLUTE> full;
        std::vector<PCUITEMID_CHILD> kids;
        IShellFolder* folder = nullptr;
        HRESULT hr = S_OK;

        for (auto& p : paths)
        {
            PIDLIST_ABSOLUTE id = nullptr;
            hr = SHParseDisplayName (p.c_str(), nullptr, &id, 0, nullptr);
            if (FAILED (hr)) break;
            full.push_back (id);

            PCUITEMID_CHILD kid = nullptr;
            IShellFolder* parent = nullptr;
            hr = SHBindToParent (id, IID_IShellFolder, reinterpret_cast<void**> (&parent), &kid);
            if (FAILED (hr)) break;
            kids.push_back (kid);
            if (folder == nullptr) folder = parent; else parent->Release();
        }

        if (SUCCEEDED (hr))
            hr = folder != nullptr ? folder->GetUIObjectOf (owner, (UINT) kids.size(), kids.data(),
                                                            IID_IDataObject, nullptr, reinterpret_cast<void**> (out))
                                   : E_INVALIDARG;
        if (folder != nullptr) folder->Release();
        for (auto* id : full) CoTaskMemFree (id);
        return hr;
    }
}

Result dragFiles (HWND owner, const std::vector<std::wstring>& paths, Method method)
{
    Result r;
    if (paths.empty()) { r.code = E_INVALIDARG; return r; }

    // Refuse missing files up front: a DAW would otherwise create an empty clip.
    for (auto& p : paths)
        if (GetFileAttributesW (p.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            r.code = HRESULT_FROM_WIN32 (ERROR_FILE_NOT_FOUND);
            return r;
        }

    IDataObject* data = nullptr;
    if (method == Method::explorer) r.code = makeExplorerData (owner, paths, &data);
    else                            data = new (std::nothrow) FileListData (paths);
    if (data == nullptr) { if (SUCCEEDED (r.code)) r.code = E_OUTOFMEMORY; return r; }

    auto* source = new DropSource();
    r.code = DoDragDrop (data, source, DROPEFFECT_COPY | DROPEFFECT_LINK, &r.effect);
    r.dropped = r.code == DRAGDROP_S_DROP;
    source->Release();
    data->Release();
    return r;
}
}
