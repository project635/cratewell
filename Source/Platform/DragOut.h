// Drags files out of a window and into a DAW, Explorer, or any other drop target.
// Plain Win32 with no framework, so the finished app can use it unchanged.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace dragout
{
    enum class Method
    {
        fileList,   // CF_HDROP only: the plain format every DAW is expected to read
        explorer    // The shell's own data object: the same one Explorer hands over
    };

    struct Result
    {
        bool dropped = false;    // the target accepted the drop
        DWORD effect = 0;        // effect the target reported
        HRESULT code = S_OK;     // failure reason when the drag could not start
    };

    // Blocks until the drag ends. Only copy/link are ever offered, never move,
    // so a target cannot remove the user's original samples.
    Result dragFiles (HWND owner, const std::vector<std::wstring>& paths, Method method);
}
