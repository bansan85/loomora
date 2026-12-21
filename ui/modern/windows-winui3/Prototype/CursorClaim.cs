using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.UI.Input;
using Windows.Graphics;

namespace Loomora.WinUI.Prototype;

// Keeps the cursor of a stage over its area when Windows App SDK puts the arrow back after a render.
//
// The input thread of Windows App SDK (2.6 and 2.7, Microsoft.InputStateManager.dll) sets the cursor with user32 SetCursor.
// After each render under the pointer the system posts that thread a mouse move: its CursorManager hit-tests the pointer for
// the input site window, finds no owner and sets the arrow. A cursor that XAML sets afterwards (UIElement.ProtectedCursor)
// is ignored until the next real pointer move, so the cursor of a stage that renders on each move (a drag, the readout)
// falls back to the arrow.
//
// A stage claims its cursor here (Claim). The first claim replaces the SetCursor entries of the import table of
// Microsoft.InputStateManager.dll with SetCursorFilter, for the whole process. The filter passes every cursor on to
// SetCursor, except the arrow while a claim applies (ClaimedCursor): the claimed cursor is set in its place. Without that
// module, or when it does not import SetCursor, nothing is replaced and the cursor behaves as before.
//
// shortcut: patches an import of a Windows App SDK module, upgrade to UIElement.ProtectedCursor alone once Windows App SDK
// keeps the cursor of a XAML element after a render.
//
// Thread affinity: Claim, Release and SetCaptured are called on the UI thread. The filter runs on the input thread of
// Windows App SDK and reads the claim, an immutable record, through a volatile read.
internal static unsafe class CursorClaim
{
    // A claim: its owner (the stage), its cursor (a shared system cursor, not owned), its window, the stage's rectangle in the
    // client area of that window in physical pixels, and whether a drag of the stage captures the pointer (the claim then
    // applies anywhere).
    internal sealed record Area(object Owner, nint Cursor, nint Window, RectInt32 Client, bool Captured);

    // IDC_ARROW and the other system cursors of LoadCursorW.
    private const int IdcArrow = 32512;
    private const uint PageReadWrite = 0x04;

    // The claim in force, or null. Written on the UI thread, read on the input thread.
    private static Area? s_area;

    // user32 SetCursor and the arrow, set before the filter is installed and never changed after.
    private static nint s_setCursor;
    private static nint s_arrow;
    private static int s_installed;

    // The claim in force, or null.
    internal static Area? Current => Volatile.Read(ref s_area);

    // Puts `area` in force in place of any earlier claim. Installs the filter on the first call.
    internal static void Claim(Area area)
    {
        Install();
        Volatile.Write(ref s_area, area);
    }

    // Ends the claim of `owner`. A claim of another owner is kept.
    internal static void Release(object owner)
    {
        Area? area = Current;
        if (area != null && ReferenceEquals(area.Owner, owner))
            Interlocked.CompareExchange(ref s_area, null, area);
    }

    // Marks the claim of `owner` as captured by its drag, or no longer captured. Without a claim of `owner`, does nothing.
    internal static void SetCaptured(object owner, bool captured)
    {
        Area? area = Current;
        if (area != null && ReferenceEquals(area.Owner, owner) && area.Captured != captured)
            Interlocked.CompareExchange(ref s_area, area with { Captured = captured }, area);
    }

    // The cursor to set for a request of the input thread: the claimed cursor in place of the arrow while the claim applies
    // (a drag captures the pointer, or the pointer is in its rectangle, the right and bottom edges excluded), the requested
    // cursor otherwise. `pointer` is in client pixels of the claim's window, null when it is not known.
    internal static nint ClaimedCursor(Area? area, nint requested, nint arrow, PointInt32? pointer)
    {
        if (area == null || requested != arrow)
            return requested;
        if (area.Captured)
            return area.Cursor;
        if (pointer is not { } p)
            return requested;
        RectInt32 r = area.Client;
        bool inside = p.X >= r.X && p.X < r.X + r.Width && p.Y >= r.Y && p.Y < r.Y + r.Height;
        return inside ? area.Cursor : requested;
    }

    // The shared system cursor of a shape (LoadCursorW), the arrow for a shape without one here.
    internal static nint SystemCursor(InputSystemCursorShape shape) => LoadCursorW(0, shape switch
    {
        InputSystemCursorShape.SizeAll => 32646,
        InputSystemCursorShape.SizeNorthwestSoutheast => 32642,
        InputSystemCursorShape.SizeNortheastSouthwest => 32643,
        InputSystemCursorShape.SizeWestEast => 32644,
        InputSystemCursorShape.SizeNorthSouth => 32645,
        InputSystemCursorShape.Hand => 32649,
        _ => IdcArrow,
    });

    // The entries of the import address tables of a module that hold `target`, over all its imported DLLs. The module is a
    // PE32+ image laid out as the loader maps it: its import directory is read, not validated. Empty for another image kind.
    internal static List<nint> FindImportSlots(nint module, nint target)
    {
        var slots = new List<nint>();
        byte* image = (byte*)module;
        byte* optional = image + *(int*)(image + 0x3C) + 24;
        if (*(ushort*)optional != 0x20B)
            return slots;
        uint imports = *(uint*)(optional + 120);
        if (imports == 0)
            return slots;
        // IMAGE_IMPORT_DESCRIPTOR: 5 fields of 4 bytes, Name at 3 and FirstThunk at 4. A Name of 0 ends the list.
        for (uint* descriptor = (uint*)(image + imports); descriptor[3] != 0; descriptor += 5)
        {
            for (nint* slot = (nint*)(image + descriptor[4]); *slot != 0; slot++)
            {
                if (*slot == target)
                    slots.Add((nint)slot);
            }
        }
        return slots;
    }

    // Replaces the SetCursor imports of Microsoft.InputStateManager.dll with the filter, once per process. Does nothing when
    // the module is not loaded or does not import SetCursor, and leaves an entry as it is when its page cannot be made
    // writable.
    private static void Install()
    {
        if (Interlocked.Exchange(ref s_installed, 1) != 0)
            return;
        nint module = GetModuleHandleW("Microsoft.InputStateManager.dll");
        nint setCursor = GetProcAddress(GetModuleHandleW("user32.dll"), "SetCursor");
        if (module == 0 || setCursor == 0)
            return;
        s_setCursor = setCursor;
        s_arrow = LoadCursorW(0, IdcArrow);
        nint filter = (nint)(delegate* unmanaged<nint, nint>)&SetCursorFilter;
        foreach (nint slot in FindImportSlots(module, setCursor))
        {
            uint protection;
            if (VirtualProtect(slot, (nuint)sizeof(nint), PageReadWrite, &protection) == 0)
                continue;
            Volatile.Write(ref *(nint*)slot, filter);
            VirtualProtect(slot, (nuint)sizeof(nint), protection, &protection);
        }
    }

    // The SetCursor of the input thread: sets ClaimedCursor in place of the requested cursor. Returns the previous cursor, as
    // SetCursor does.
    [UnmanagedCallersOnly]
    private static nint SetCursorFilter(nint cursor)
    {
        Area? area = Current;
        nint chosen = cursor;
        if (area != null && cursor == s_arrow)
            chosen = ClaimedCursor(area, cursor, s_arrow, area.Captured ? null : PointerIn(area.Window));
        return ((delegate* unmanaged<nint, nint>)s_setCursor)(chosen);
    }

    // The pointer in client pixels of `window`, or null when it cannot be read.
    private static PointInt32? PointerIn(nint window)
    {
        PointInt32 point;
        if (GetCursorPos(&point) == 0 || ScreenToClient(window, &point) == 0)
            return null;
        return point;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern nint GetModuleHandleW(string name);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, BestFitMapping = false)]
    private static extern nint GetProcAddress(nint module, string name);

    [DllImport("kernel32.dll")]
    private static extern int VirtualProtect(nint address, nuint size, uint protection, uint* previous);

    [DllImport("user32.dll")]
    private static extern nint LoadCursorW(nint instance, nint name);

    [DllImport("user32.dll")]
    private static extern int GetCursorPos(PointInt32* point);

    [DllImport("user32.dll")]
    private static extern int ScreenToClient(nint window, PointInt32* point);
}
