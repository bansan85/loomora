// The checks of PostedWheelFilter: the wheel messages (IsWheel) and the signed turn of a wheel message (WheelDelta), and the
// filtering of a message-only test window created in this thread (Subclass): the turns given to Turned, the turns that reach
// the window procedure, and WM_USER. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.Prototype;

internal static unsafe class PostedWheelFilterSelfTest
{
    private const string TestClass = "LoomoraSelfTestWheelWindow";
    private const uint WmMouseWheel = 0x020A;
    private const uint WmMouseHWheel = 0x020E;
    private const uint WmUser = 0x0400;
    // A wheel turn of one notch in the high word of wParam, without and with MK_CONTROL (0x0008) in the low word.
    private static readonly nint Turn = (nint)(138 << 16);
    private static readonly nint TurnWithControl = (nint)((138 << 16) | 8);
    // A horizontal turn of one notch to the left (-138) in the high word of wParam.
    private static readonly nint LeftTurn = unchecked((nint)0xFF760000L);
    private static readonly nint UserResult = 7;
    private static readonly nint MessageOnlyParent = -3;

    // The messages received by the test window procedure.
    private static int s_received;

    // The turns given to the handler (RecordTurn): how many, and the last one.
    private static int s_turns;
    private static PostedWheelTurn s_turn;

    internal static void Run(List<string> failures)
    {
        CheckIsWheel(failures);
        CheckDelta(failures);
        CheckWindow(failures);
    }

    private static void CheckIsWheel(List<string> failures)
    {
        Expect(failures, PostedWheelFilter.IsWheel(0x020A), "WM_MOUSEWHEEL is a wheel turn");
        Expect(failures, PostedWheelFilter.IsWheel(0x020E), "WM_MOUSEHWHEEL is a wheel turn");
        Expect(failures, !PostedWheelFilter.IsWheel(0x0200), "WM_MOUSEMOVE is not a wheel turn");
        Expect(failures, !PostedWheelFilter.IsWheel(0x0100), "WM_KEYDOWN is not a wheel turn");
    }

    private static void CheckDelta(List<string> failures)
    {
        Expect(failures, PostedWheelFilter.WheelDelta((nint)((138 << 16) | 8)) == 138, "the wheel turn is the high word of wParam");
        Expect(failures, PostedWheelFilter.WheelDelta(unchecked((nint)0xFF760008L)) == -138, "a negative wheel turn is read as signed");
        Expect(failures, PostedWheelFilter.WheelDelta((nint)0x00000008L) == 0, "a zero high word is a wheel turn of 0");
    }

    // Registers a window class, creates its message-only window and runs the checks on it. Both are removed in any case.
    private static void CheckWindow(List<string> failures)
    {
        nint instance = GetModuleHandleW(null);
        nint className = Marshal.StringToHGlobalUni(TestClass);
        var wc = new WndClassExW
        {
            Size = (uint)sizeof(WndClassExW),
            WndProc = (nint)(delegate* unmanaged<nint, uint, nint, nint, nint>)&TestWindowProc,
            Instance = instance,
            ClassName = className,
        };
        bool registered = false;
        nint window = 0;
        try
        {
            registered = RegisterClassExW(&wc) != 0;
            Expect(failures, registered, "the test window class is registered");
            if (!registered)
                return;
            window = CreateWindowExW(0, className, null, 0, 0, 0, 0, 0, MessageOnlyParent, 0, instance, 0);
            Expect(failures, window != 0, "the test window is created");
            if (window == 0)
                return;
            Expect(failures, PostedWheelFilter.Subclass(window), "the test window is subclassed");
            CheckTurns(failures, window);
            CheckOtherMessage(failures, window);
        }
        finally
        {
            if (window != 0)
                Expect(failures, DestroyWindow(window) != 0, "the test window is destroyed");
            if (registered)
                Expect(failures, UnregisterClassW(className, instance) != 0, "the test window class is unregistered");
            Marshal.FreeHGlobal(className);
        }
    }

    // Runs the checks of the turns. The handler is saved before them and restored after them.
    private static void CheckTurns(List<string> failures, nint window)
    {
        Action<PostedWheelTurn>? saved = PostedWheelFilter.Turned;
        try
        {
            CheckTurnsGiven(failures, window);
            CheckTurnWithoutHandler(failures, window);
        }
        finally
        {
            PostedWheelFilter.Turned = saved;
        }
    }

    // A wheel turn with Ctrl and a horizontal turn are given to the handler with their delta, their axis and Ctrl. Neither reaches
    // the window procedure.
    private static void CheckTurnsGiven(List<string> failures, nint window)
    {
        PostedWheelFilter.Turned = RecordTurn;
        int before = s_received;
        s_turns = 0;
        SendMessageW(window, WmMouseWheel, TurnWithControl, 0);
        Expect(failures, s_turns == 1 && s_turn.Delta == 138 && !s_turn.Horizontal && s_turn.Control,
            "a wheel turn with Ctrl is given to the handler with its delta, its axis and Ctrl");
        Expect(failures, s_received == before, "a wheel turn that is given to the handler does not reach the window procedure");

        before = s_received;
        s_turns = 0;
        SendMessageW(window, WmMouseHWheel, LeftTurn, 0);
        Expect(failures, s_turns == 1 && s_turn.Delta == -138 && s_turn.Horizontal,
            "a horizontal turn is given to the handler with its negative delta");
        Expect(failures, s_received == before, "a horizontal turn that is given to the handler does not reach the window procedure");
    }

    // Without a handler, a wheel turn is dropped: it does not reach the window procedure.
    private static void CheckTurnWithoutHandler(List<string> failures, nint window)
    {
        PostedWheelFilter.Turned = null;
        int before = s_received;
        SendMessageW(window, WmMouseWheel, Turn, 0);
        Expect(failures, s_received == before, "a wheel turn without a handler does not reach the window procedure");
    }

    // WM_USER is not a wheel turn: it reaches the window procedure once, and its result is the one of the procedure.
    private static void CheckOtherMessage(List<string> failures, nint window)
    {
        int before = s_received;
        nint result = SendMessageW(window, WmUser, 0, 0);
        Expect(failures, s_received == before + 1 && result == UserResult, "WM_USER reaches the window procedure once");
    }

    // The handler of the checks: counts the turn and keeps it.
    private static void RecordTurn(PostedWheelTurn turn)
    {
        s_turns++;
        s_turn = turn;
    }

    // The window procedure of the test window: counts the messages and answers WM_USER with UserResult. A wheel turn gets 0,
    // so that DefWindowProc does not pass it on to another window. The other messages go to DefWindowProc.
    [UnmanagedCallersOnly]
    private static nint TestWindowProc(nint window, uint message, nint wParam, nint lParam)
    {
        s_received++;
        if (message == WmUser)
            return UserResult;
        if (message == WmMouseWheel)
            return 0;
        return DefWindowProcW(window, message, wParam, lParam);
    }

    // WNDCLASSEXW: the window class of the test window.
    [StructLayout(LayoutKind.Sequential)]
    private struct WndClassExW
    {
        public uint Size;
        public uint Style;
        public nint WndProc;
        public int ClassExtra;
        public int WindowExtra;
        public nint Instance;
        public nint Icon;
        public nint Cursor;
        public nint Background;
        public nint MenuName;
        public nint ClassName;
        public nint IconSmall;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern nint GetModuleHandleW(string? name);

    [DllImport("user32.dll")]
    private static extern ushort RegisterClassExW(WndClassExW* wc);

    [DllImport("user32.dll")]
    private static extern int UnregisterClassW(nint className, nint instance);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern nint CreateWindowExW(uint exStyle, nint className, string? windowName, uint style, int x, int y,
        int width, int height, nint parent, nint menu, nint instance, nint param);

    [DllImport("user32.dll")]
    private static extern int DestroyWindow(nint window);

    [DllImport("user32.dll")]
    private static extern nint SendMessageW(nint window, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern nint DefWindowProcW(nint window, uint message, nint wParam, nint lParam);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("posted wheel filter, " + what);
    }
}
