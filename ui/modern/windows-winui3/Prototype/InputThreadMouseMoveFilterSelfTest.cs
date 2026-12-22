// The checks of InputThreadMouseMoveFilter: the messages it drops (Drops), and the subclassing of a message-only window of
// this process (FindWindows, HasClass, Subclass, Unsubclass) on a test window created in this thread. Called by Settings.SelfTest.
// Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.Prototype;

internal static unsafe class InputThreadMouseMoveFilterSelfTest
{
    private const string TestClass = "LoomoraSelfTestInputWindow";
    private const uint WmMouseMove = 0x0200;
    private const uint WmUser = 0x0400;
    private static readonly nint UserResult = 7;
    private static readonly nint MessageOnlyParent = -3;

    // The messages received by the test window procedure.
    private static int s_received;

    internal static void Run(List<string> failures)
    {
        CheckDrops(failures);
        CheckWindow(failures);
    }

    private static void CheckDrops(List<string> failures)
    {
        Expect(failures, InputThreadMouseMoveFilter.Drops(WmMouseMove), "WM_MOUSEMOVE is dropped");
        Expect(failures, !InputThreadMouseMoveFilter.Drops(0x0020), "WM_SETCURSOR is passed on");
        Expect(failures, !InputThreadMouseMoveFilter.Drops(0x02A3), "WM_MOUSELEAVE is passed on");
        Expect(failures, !InputThreadMouseMoveFilter.Drops(0x0245), "WM_POINTERUPDATE is passed on");
        Expect(failures, !InputThreadMouseMoveFilter.Drops(WmUser), "WM_USER is passed on");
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
            CheckFind(failures, window);
            CheckClass(failures, window);
            CheckSubclass(failures, window);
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

    private static void CheckFind(List<string> failures, nint window)
    {
        Expect(failures, InputThreadMouseMoveFilter.FindWindows(TestClass, (uint)Environment.ProcessId).Contains(window),
            "FindWindows finds the test window of this process");
        Expect(failures, InputThreadMouseMoveFilter.FindWindows(TestClass, 0).Count == 0,
            "FindWindows skips the windows of another process");
    }

    private static void CheckClass(List<string> failures, nint window)
    {
        Expect(failures, InputThreadMouseMoveFilter.HasClass(window, TestClass), "HasClass finds the class of the test window");
        Expect(failures, !InputThreadMouseMoveFilter.HasClass(window, "OtherClass"), "HasClass rejects another class");
        Expect(failures, !InputThreadMouseMoveFilter.HasClass(0, TestClass), "HasClass of no window is false");
    }

    // Each send counts the messages that reached the test window procedure, to tell a dropped message from a passed one.
    private static void CheckSubclass(List<string> failures, nint window)
    {
        int before = s_received;
        SendMessageW(window, WmMouseMove, 0, 0);
        Expect(failures, s_received == before + 1, "WM_MOUSEMOVE reaches the window procedure before the subclassing");

        Expect(failures, InputThreadMouseMoveFilter.Subclass(window), "the test window is subclassed");
        before = s_received;
        nint result = SendMessageW(window, WmMouseMove, 0, 0);
        Expect(failures, result == 0 && s_received == before, "the subclassing drops WM_MOUSEMOVE");
        result = SendMessageW(window, WmUser, 0, 0);
        Expect(failures, result == UserResult && s_received == before + 1, "the subclassing passes WM_USER on once");

        Expect(failures, InputThreadMouseMoveFilter.Subclass(window), "a second subclassing of the window succeeds");
        before = s_received;
        result = SendMessageW(window, WmUser, 0, 0);
        Expect(failures, result == UserResult && s_received == before + 1,
            "a second subclassing does not wrap the window procedure twice");

        Expect(failures, InputThreadMouseMoveFilter.Unsubclass(window), "the test window is unsubclassed");
        before = s_received;
        SendMessageW(window, WmMouseMove, 0, 0);
        Expect(failures, s_received == before + 1, "after the unsubclassing WM_MOUSEMOVE reaches the window procedure again");
    }

    // The window procedure of the test window: counts the messages and answers WM_USER with UserResult.
    [UnmanagedCallersOnly]
    private static nint TestWindowProc(nint window, uint message, nint wParam, nint lParam)
    {
        s_received++;
        return message == WmUser ? UserResult : DefWindowProcW(window, message, wParam, lParam);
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
            failures.Add("input thread filter, " + what);
    }
}
