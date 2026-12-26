using System;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.Prototype;

// A wheel turn that a program posted: the window that owns the input window, the turn (120 for one notch, positive when the wheel is
// pushed away, or to the right for a horizontal turn), and whether Ctrl is down.
internal readonly record struct PostedWheelTurn(nint Window, int Delta, bool Horizontal, bool Control);

// Filters the wheel turns that a program posts to the input windows of WinUI (class InputSiteWindowClass).
//
// The Synaptics touchpad driver zooms this way: it presses Ctrl and posts WM_MOUSEWHEEL. WinUI gives a posted turn the time 0.
// When a key message waits in the queue of the UI thread as the turn comes back from the input thread, Microsoft.UI.Input.dll
// ends the process (0xC0000409, HRESULT 0x8000FFFF).
//
// A real wheel does not use this message: WinUI reads it on its input thread. Every posted turn is dropped here and given to
// Turned, which applies it (PostedWheelRouter).
//
// Install sets a WinEvent hook (EVENT_OBJECT_CREATE) that subclasses each input window at its creation: the one of the main
// window and the one of each windowed popup.
//
// shortcut: subclasses a window of Windows App SDK. Remove once Windows App SDK gives a posted wheel turn its time (2.7.2 does not).
//
// Thread affinity: everything runs on the UI thread, which owns the input windows and the handler (Turned). The hook is out of
// context, so its callback runs through the message loop of the thread that set it.
internal static unsafe class PostedWheelFilter
{
    // The class name of the input windows of WinUI.
    private const string InputSiteClass = "InputSiteWindowClass";
    private const uint WmNcDestroy = 0x0082;
    private const uint WmMouseWheel = 0x020A;
    private const uint WmMouseHWheel = 0x020E;
    // MK_CONTROL: Ctrl is down in the key state of a wheel message (low word of wParam).
    private const int MkControl = 0x0008;
    // VK_CONTROL: the virtual key of Ctrl, for GetKeyState and GetAsyncKeyState.
    private const int VkControl = 0x11;
    private const uint EventObjectCreate = 0x8000;
    private const uint WinEventOutOfContext = 0;
    // GA_ROOTOWNER: the main window of an input window, also for a popup.
    private const uint RootOwner = 3;
    // The id of the subclass: a second SetWindowSubclass with the same id does not wrap the window again.
    private static readonly nuint SubclassId = 1;

    // The WinEvent hook of the UI thread, 0 until it is set. Never removed.
    private static nint s_hook;

    // Takes each filtered turn, on the UI thread. Set by PostedWheelRouter.
    internal static Action<PostedWheelTurn>? Turned { get; set; }

    // The subclass procedure as a native function pointer.
    private static nint SubclassProc => (nint)(delegate* unmanaged<nint, uint, nint, nint, nuint, nuint, nint>)&WindowProc;

    // Sets the hook that filters the input windows created later on this thread, so it must run before the first window is made.
    // True when the hook is set. Safe to call many times.
    internal static bool Install()
    {
        if (s_hook == 0)
        {
            nint callback = (nint)(delegate* unmanaged<nint, uint, nint, int, int, uint, uint, void>)&OnObjectCreated;
            s_hook = SetWinEventHook(EventObjectCreate, EventObjectCreate, 0, callback, (uint)Environment.ProcessId,
                GetCurrentThreadId(), WinEventOutOfContext);
        }
        return s_hook != 0;
    }

    // True for WM_MOUSEWHEEL and WM_MOUSEHWHEEL.
    internal static bool IsWheel(uint message) => message == WmMouseWheel || message == WmMouseHWheel;

    // The signed turn of a wheel message, in its high word (120 for one notch).
    internal static int WheelDelta(nint wParam) => (short)(wParam >> 16);

    // Filters the wheel turns of `window`. True when the window is filtered, also when it already was.
    internal static bool Subclass(nint window) => SetWindowSubclass(window, SubclassProc, SubclassId, 0) != 0;

    // True when Ctrl is down for the sender of the turn (MK_CONTROL), for the messages read so far (GetKeyState), or now
    // (GetAsyncKeyState). The last two differ while a key message waits in the queue.
    internal static bool IsControlDown(nint wParam) =>
        (wParam & MkControl) != 0 || GetKeyState(VkControl) < 0 || GetAsyncKeyState(VkControl) < 0;

    // The subclass procedure of an input window, on the UI thread. A posted wheel turn is always dropped here and given to Turned.
    // Every other message goes on to the next procedure.
    [UnmanagedCallersOnly]
    private static nint WindowProc(nint window, uint message, nint wParam, nint lParam, nuint id, nuint data)
    {
        // Removes the subclass as the window is destroyed. The message then goes on to the default procedure.
        if (message == WmNcDestroy)
            RemoveWindowSubclass(window, SubclassProc, id);
        if (IsWheel(message))
        {
            Turned?.Invoke(new PostedWheelTurn(GetAncestor(window, RootOwner), WheelDelta(wParam), message == WmMouseHWheel,
                IsControlDown(wParam)));
            return 0;
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }

    // The WinEvent callback of EVENT_OBJECT_CREATE: subclasses a new input window. Only the window itself (object and child 0) is
    // checked. Runs on the UI thread, through its message loop.
    [UnmanagedCallersOnly]
    private static void OnObjectCreated(nint hook, uint eventType, nint window, int objectId, int childId, uint thread, uint time)
    {
        if (objectId != 0 || childId != 0 || !InputThreadMouseMoveFilter.HasClass(window, InputSiteClass))
            return;
        if (!Subclass(window))
            Console.Error.WriteLine("loomora: an input window is not subclassed, its posted wheel turns are not filtered");
    }

    [DllImport("user32.dll")]
    private static extern nint SetWinEventHook(uint eventMin, uint eventMax, nint module, nint callback, uint processId,
        uint threadId, uint flags);

    [DllImport("user32.dll")]
    private static extern short GetKeyState(int virtualKey);

    [DllImport("user32.dll")]
    private static extern short GetAsyncKeyState(int virtualKey);

    [DllImport("user32.dll")]
    private static extern nint GetAncestor(nint window, uint flags);

    [DllImport("comctl32.dll")]
    private static extern int SetWindowSubclass(nint window, nint proc, nuint id, nuint data);

    [DllImport("comctl32.dll")]
    private static extern int RemoveWindowSubclass(nint window, nint proc, nuint id);

    [DllImport("comctl32.dll")]
    private static extern nint DefSubclassProc(nint window, uint message, nint wParam, nint lParam);

    [DllImport("kernel32.dll")]
    private static extern uint GetCurrentThreadId();
}
