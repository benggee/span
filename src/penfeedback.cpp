#include "penfeedback.h"

#include <QWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tpcshrd.h>

namespace {
constexpr wchar_t TabletPenServiceProperty[] = L"MicrosoftTabletPenServiceProperty";
constexpr DWORD_PTR FeedbackDisabled = TABLET_DISABLE_PRESSANDHOLD
                                       | TABLET_DISABLE_PENTAPFEEDBACK
                                       | TABLET_DISABLE_PENBARRELFEEDBACK
                                       | TABLET_DISABLE_FLICKS;

HWND nativeWindow(QWindow *window)
{
    return window ? reinterpret_cast<HWND>(window->winId()) : nullptr;
}
}
#endif

bool PenFeedback::suppressForWindow(QWindow *window)
{
#ifdef Q_OS_WIN
    const HWND handle = nativeWindow(window);
    if (!handle)
        return false;

    // Microsoft's tablet gesture contract for a window: disable the press-and-hold
    // ring, pen tap waves, barrel-button circle and pen flicks in this HWND only.
    // Wacom's Windows Ink path and Windows' own tablet service both honour this.
    const ATOM atom = ::GlobalAddAtomW(TabletPenServiceProperty);
    const BOOL applied = ::SetPropW(handle, TabletPenServiceProperty,
                                    reinterpret_cast<HANDLE>(FeedbackDisabled));
    if (atom != 0)
        ::GlobalDeleteAtom(atom);
    return applied != FALSE;
#else
    Q_UNUSED(window);
    return true;
#endif
}

bool PenFeedback::isSuppressedForWindow(QWindow *window)
{
#ifdef Q_OS_WIN
    const HWND handle = nativeWindow(window);
    if (!handle)
        return false;
    const HANDLE value = ::GetPropW(handle, TabletPenServiceProperty);
    const DWORD_PTR flags = reinterpret_cast<DWORD_PTR>(value);
    constexpr DWORD_PTR Required = TABLET_DISABLE_PRESSANDHOLD | TABLET_DISABLE_PENTAPFEEDBACK;
    return (flags & Required) == Required;
#else
    Q_UNUSED(window);
    return true;
#endif
}
