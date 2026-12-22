using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.Prototype;

// Drops the WM_MOUSEMOVE messages that the system posts to the message-only window of the Windows App SDK input thread
// (class MITMessageOnlyWindowClass). The system posts them once a second while the pointer is over that window, and after
// each render under the pointer. For each one the input thread hit-tests the pointer by HWND, finds no owner and sets the
// arrow, which XAML only replaces at the next real pointer move. Real pointer input does not use these messages.
//
// The input thread makes one such window for each windowed popup (a ComboBox dropdown, for example) at its first opening,
// and keeps it. Install filters the windows that exist, and a WinEvent hook (EVENT_OBJECT_CREATE) filters each one created later.
//
// Known effect: when the UI changes under a still pointer, its cursor follows at the next real pointer move.
//
// shortcut: subclasses a window of Windows App SDK, remove once Windows App SDK keeps the XAML cursor between real pointer moves.
//
// Thread affinity: Install, FindWindows, Subclass, Unsubclass and the hook callback run on the UI thread. The hook is out of
// context, so its callback runs on the thread that set it, through that thread's message loop. WindowProc runs on the input
// thread and reads the original procedures from a concurrent dictionary, filled before each window is subclassed.
internal static unsafe class InputThreadMouseMoveFilter
{
    // The class name of the message-only window of the input thread.
    internal const string InputThreadWindowClass = "MITMessageOnlyWindowClass";

    private const int GwlpWndProc = -4;
    private const uint WmMouseMove = 0x0200;
    private const uint EventObjectCreate = 0x8000;
    private const uint WinEventOutOfContext = 0;
    private static readonly nint MessageOnlyParent = -3;

    // The original window procedure of each filtered window.
    private static readonly ConcurrentDictionary<nint, nint> s_original = new();

    // The WinEvent hook of this process, 0 until it is set. Written by Install on the UI thread only, and never removed.
    private static nint s_hook;

    // True for the messages that the filter drops: WM_MOUSEMOVE only.
    internal static bool Drops(uint message) => message == WmMouseMove;

    // Filters the input thread windows of this process that exist, and sets the hook that filters the ones created later
    // (once: a failed hook is tried again). A window that cannot be filtered is left out. Returns how many windows are
    // filtered now. Safe to call many times. Runs on the UI thread.
    internal static int Install()
    {
        if (s_hook == 0)
        {
            nint callback = (nint)(delegate* unmanaged<nint, uint, nint, int, int, uint, uint, void>)&OnObjectCreated;
            s_hook = SetWinEventHook(EventObjectCreate, EventObjectCreate, 0, callback, (uint)Environment.ProcessId, 0,
                WinEventOutOfContext);
        }
        foreach (nint window in FindWindows(InputThreadWindowClass, (uint)Environment.ProcessId))
            Subclass(window);
        return s_original.Count;
    }

    // The message-only windows of class `className` that belong to the process `processId`. Empty when there are none.
    internal static List<nint> FindWindows(string className, uint processId)
    {
        var windows = new List<nint>();
        nint window = 0;
        while ((window = FindWindowExW(MessageOnlyParent, window, className, null)) != 0)
        {
            uint pid = 0;
            if (GetWindowThreadProcessId(window, &pid) != 0 && pid == processId)
                windows.Add(window);
        }
        return windows;
    }

    // True when `window` is of the window class `className`. False when the class name of the window cannot be read.
    internal static bool HasClass(nint window, string className)
    {
        const int capacity = 256;
        char* buffer = stackalloc char[capacity];
        int length = GetClassNameW(window, buffer, capacity);
        return length > 0 && new string(buffer, 0, length).Equals(className, StringComparison.Ordinal);
    }

    // Replaces the window procedure of `window` with the filter and keeps the original one. True when the window is filtered,
    // also when it already was. False when its procedure cannot be replaced.
    internal static bool Subclass(nint window)
    {
        if (s_original.ContainsKey(window))
            return true;
        nint filter = (nint)(delegate* unmanaged<nint, uint, nint, nint, nint>)&WindowProc;
        s_original[window] = GetWindowLongPtrW(window, GwlpWndProc);
        nint previous = SetWindowLongPtrW(window, GwlpWndProc, filter);
        if (previous == 0)
        {
            s_original.TryRemove(window, out _);
            return false;
        }
        s_original[window] = previous;
        return true;
    }

    // Puts back the original window procedure of `window`. True when the window is no longer filtered. False when it is not
    // filtered, or when its procedure cannot be restored.
    internal static bool Unsubclass(nint window)
    {
        if (!s_original.TryGetValue(window, out nint original))
            return false;
        if (SetWindowLongPtrW(window, GwlpWndProc, original) == 0)
            return false;
        s_original.TryRemove(window, out _);
        return true;
    }

    // The window procedure of a filtered window, on the input thread: returns 0 for a dropped message and passes the others on.
    [UnmanagedCallersOnly]
    private static nint WindowProc(nint hwnd, uint message, nint wParam, nint lParam)
    {
        if (Drops(message))
            return 0;
        return s_original.TryGetValue(hwnd, out nint original)
            ? CallWindowProcW(original, hwnd, message, wParam, lParam)
            : DefWindowProcW(hwnd, message, wParam, lParam);
    }

    // The WinEvent callback of EVENT_OBJECT_CREATE: filters a new input thread window. Only the window itself (object and child
    // 0) is checked. Runs on the UI thread, through its message loop.
    [UnmanagedCallersOnly]
    private static void OnObjectCreated(nint hook, uint eventType, nint window, int objectId, int childId, uint thread, uint time)
    {
        if (objectId == 0 && childId == 0 && HasClass(window, InputThreadWindowClass))
            Subclass(window);
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern nint FindWindowExW(nint parent, nint after, string? className, string? title);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetClassNameW(nint hwnd, char* className, int maxCount);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(nint hwnd, uint* pid);

    [DllImport("user32.dll")]
    private static extern nint SetWinEventHook(uint eventMin, uint eventMax, nint module, nint callback, uint processId,
        uint threadId, uint flags);

    [DllImport("user32.dll")]
    private static extern nint GetWindowLongPtrW(nint hwnd, int index);

    [DllImport("user32.dll")]
    private static extern nint SetWindowLongPtrW(nint hwnd, int index, nint value);

    [DllImport("user32.dll")]
    private static extern nint CallWindowProcW(nint proc, nint hwnd, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern nint DefWindowProcW(nint hwnd, uint message, nint wParam, nint lParam);
}
