// The `drop` step: a file dropped on the main window the way a file drag and drop does it. The
// window is an OLE drop target (the framework registers one for its content window): the step
// finds that target, hands it a data object that carries the file (the one the shell makes for a
// file: a file drop list), and runs the drop sequence on it (DragEnter, DragOver, Drop). No mouse
// moves; a window that accepts no file (no drop effect after DragEnter) makes the step fail.
// Every member must run on the UI thread.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;

namespace Loomora.WinUI.UiTest;

internal static class FileDrop
{
    private const int DropEffectCopy = 1;
    private const int DropEffectMove = 2;
    private const int DropEffectLink = 4;
    private const int AllEffects = DropEffectCopy | DropEffectMove | DropEffectLink;

    [StructLayout(LayoutKind.Sequential)]
    private struct Point
    {
        public int X;
        public int Y;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect
    {
        public int Left, Top, Right, Bottom;
    }

    private delegate bool EnumChildProc(IntPtr window, IntPtr parameter);

    [DllImport("user32.dll")]
    private static extern bool EnumChildWindows(IntPtr parent, EnumChildProc callback, IntPtr parameter);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetPropW(IntPtr window, string name);

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr window, out Rect rect);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
    private static extern void SHCreateItemFromParsingName(string path, IntPtr context, ref Guid riid,
                                                           [MarshalAs(UnmanagedType.Interface)] out IShellItem item);

    [ComImport, Guid("43826d1e-e718-42ee-bc55-a1e261c37bfe"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IShellItem
    {
        void BindToHandler(IntPtr bindContext, ref Guid handler, ref Guid riid, out IntPtr result);
    }

    [ComImport, Guid("00000122-0000-0000-c000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDropTarget
    {
        [PreserveSig]
        int DragEnter([MarshalAs(UnmanagedType.Interface)] IDataObject data, int keyState, Point point, ref int effect);

        [PreserveSig]
        int DragOver(int keyState, Point point, ref int effect);

        [PreserveSig]
        int DragLeave();

        [PreserveSig]
        int Drop([MarshalAs(UnmanagedType.Interface)] IDataObject data, int keyState, Point point, ref int effect);
    }

    // The data object of a file, as the shell makes it for a drag of that file.
    private static IDataObject DataObjectOf(string path)
    {
        Guid shellItem = new Guid("43826d1e-e718-42ee-bc55-a1e261c37bfe");
        SHCreateItemFromParsingName(path, IntPtr.Zero, ref shellItem, out IShellItem item);
        Guid handler = new Guid("b8c0bd9f-ed24-455c-83e6-d5390c4fe8c4"); // BHID_DataObject
        Guid dataObject = new Guid("0000010e-0000-0000-c000-000000000046");
        item.BindToHandler(IntPtr.Zero, ref handler, ref dataObject, out IntPtr result);
        return (IDataObject)Marshal.GetObjectForIUnknown(result);
    }

    // The window and its child windows, in the order of the window tree.
    private static List<IntPtr> WindowTree(IntPtr top)
    {
        var all = new List<IntPtr> { top };
        EnumChildProc collect = (window, parameter) =>
        {
            all.Add(window);
            return true;
        };
        EnumChildWindows(top, collect, IntPtr.Zero);
        GC.KeepAlive(collect);
        return all;
    }

    // Drops the file on the middle of the window. Throws PeerException when no window of the tree
    // is a drop target or the target accepts no file.
    internal static void Drop(IntPtr top, string path)
    {
        if (!GetWindowRect(top, out Rect rect))
            throw new PeerException("the main window has no bounds");
        var point = new Point { X = (rect.Left + rect.Right) / 2, Y = (rect.Top + rect.Bottom) / 2 };
        IDataObject data;
        try
        {
            data = DataObjectOf(path);
        }
        catch (Exception e) when (e is COMException || e is InvalidCastException)
        {
            throw new PeerException("cannot make the data object of " + path + ": " + e.Message.Trim());
        }

        bool anyTarget = false;
        foreach (IntPtr window in WindowTree(top))
        {
            IntPtr raw = GetPropW(window, "OleDropTargetInterface");
            if (raw == IntPtr.Zero)
                continue;
            anyTarget = true;
            var target = (IDropTarget)Marshal.GetObjectForIUnknown(raw);
            int effect = AllEffects;
            if (target.DragEnter(data, 0, point, ref effect) != 0 || effect == 0)
            {
                target.DragLeave();
                continue;
            }
            effect = AllEffects;
            target.DragOver(0, point, ref effect);
            effect = AllEffects;
            int status = target.Drop(data, 0, point, ref effect);
            if (status != 0)
                throw new PeerException("the drop was refused (HRESULT 0x" + status.ToString("X8") + ")");
            return;
        }
        throw new PeerException(anyTarget ? NoEffectMessage : NoTargetMessage);
    }

    private const string NoEffectMessage = "the main window accepts no file drop (no drop effect)";
    private const string NoTargetMessage = "the main window is not a drop target";

    // True when Drop failed because no window of the tree registers an OLE drop target.
    internal static bool IsNoTarget(PeerException e) => e.Message == NoTargetMessage;
}
