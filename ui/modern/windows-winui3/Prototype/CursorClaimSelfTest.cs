// The checks of CursorClaim that need no window: the cursor chosen for a request of the input thread (ClaimedCursor), the
// claim kept per owner (Claim, Release, SetCaptured), and the import table entries found in a PE image laid out in memory
// (FindImportSlots). Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using Windows.Graphics;

namespace Loomora.WinUI.Prototype;

internal static unsafe class CursorClaimSelfTest
{
    // Cursor handles for the checks: they are only compared, never shown.
    private const long Arrow = 0x10003;
    private const long Claimed = 0x10011;
    private const long Other = 0x10013;

    internal static void Run(List<string> failures)
    {
        CheckChoice(failures);
        CheckCaptured(failures);
        CheckOwners(failures);
        CheckImportSlots(failures);
    }

    private static CursorClaim.Area AreaOf(object owner, bool captured) =>
        new CursorClaim.Area(owner, (nint)Claimed, 1, new RectInt32(10, 20, 100, 50), captured);

    private static nint Choose(CursorClaim.Area? area, long requested, PointInt32? pointer) =>
        CursorClaim.ClaimedCursor(area, (nint)requested, (nint)Arrow, pointer);

    private static void CheckChoice(List<string> failures)
    {
        CursorClaim.Area area = AreaOf(new object(), false);
        Expect(failures, Choose(null, Arrow, new PointInt32(15, 25)) == (nint)Arrow, "without a claim the arrow is kept");
        Expect(failures, Choose(area, Arrow, new PointInt32(15, 25)) == (nint)Claimed,
            "the arrow over the claimed rectangle becomes the claimed cursor");
        Expect(failures, Choose(area, Other, new PointInt32(15, 25)) == (nint)Other,
            "a cursor other than the arrow is kept over the rectangle");
        Expect(failures, Choose(area, Arrow, new PointInt32(10, 20)) == (nint)Claimed, "the top left corner is in the rectangle");
        Expect(failures, Choose(area, Arrow, new PointInt32(5, 25)) == (nint)Arrow, "the arrow left of the rectangle is kept");
        Expect(failures, Choose(area, Arrow, new PointInt32(110, 25)) == (nint)Arrow, "the right edge is out of the rectangle");
        Expect(failures, Choose(area, Arrow, new PointInt32(15, 70)) == (nint)Arrow, "the bottom edge is out of the rectangle");
        Expect(failures, Choose(area, Arrow, null) == (nint)Arrow, "the arrow is kept when the pointer is not known");
    }

    private static void CheckCaptured(List<string> failures)
    {
        CursorClaim.Area area = AreaOf(new object(), true);
        Expect(failures, Choose(area, Arrow, new PointInt32(500, 500)) == (nint)Claimed,
            "a claim captured by a drag applies out of its rectangle");
        Expect(failures, Choose(area, Arrow, null) == (nint)Claimed, "a captured claim applies when the pointer is not known");
        Expect(failures, Choose(area, Other, null) == (nint)Other, "a captured claim keeps a cursor other than the arrow");
    }

    private static void CheckOwners(List<string> failures)
    {
        object first = new object();
        object second = new object();
        CursorClaim.Claim(AreaOf(first, false));
        CursorClaim.Release(second);
        Expect(failures, CursorClaim.Current?.Owner == first, "the release by another owner keeps the claim");
        CursorClaim.SetCaptured(second, true);
        Expect(failures, CursorClaim.Current is { Captured: false }, "another owner does not capture the claim");
        CursorClaim.SetCaptured(first, true);
        Expect(failures, CursorClaim.Current is { Captured: true }, "the owner captures its claim");
        CursorClaim.SetCaptured(first, false);
        Expect(failures, CursorClaim.Current is { Captured: false }, "the owner ends the capture of its claim");
        CursorClaim.Release(first);
        Expect(failures, CursorClaim.Current == null, "the release by the owner ends the claim");
        CursorClaim.SetCaptured(first, true);
        Expect(failures, CursorClaim.Current == null, "a capture without a claim makes none");
    }

    // A PE32+ image laid out in memory: two import descriptors, then the terminating one. The first imports Other then the
    // target, the second imports the target.
    private static void CheckImportSlots(List<string> failures)
    {
        const long target = 0x123456789A;
        byte[] image = new byte[0x400];
        fixed (byte* p = image)
        {
            *(int*)(p + 0x3C) = 0x80;             // e_lfanew
            *(uint*)(p + 0x80) = 0x00004550;      // "PE\0\0"
            *(ushort*)(p + 0x98) = 0x20B;         // PE32+ magic
            *(uint*)(p + 0x98 + 120) = 0x200;     // import directory
            *(uint*)(p + 0x200 + 12) = 0x300;     // descriptor 0: name
            *(uint*)(p + 0x200 + 16) = 0x340;     // descriptor 0: import address table
            *(uint*)(p + 0x214 + 12) = 0x310;     // descriptor 1: name
            *(uint*)(p + 0x214 + 16) = 0x380;     // descriptor 1: import address table
            *(long*)(p + 0x340) = Other;
            *(long*)(p + 0x348) = target;
            *(long*)(p + 0x380) = target;
            nint module = (nint)p;
            List<nint> slots = CursorClaim.FindImportSlots(module, unchecked((nint)target));
            Expect(failures, slots.Count == 2 && slots[0] == module + 0x348 && slots[1] == module + 0x380,
                "the import slots of the target are found in every descriptor");
            Expect(failures, CursorClaim.FindImportSlots(module, (nint)0x42).Count == 0, "a function not imported has no slot");
            *(ushort*)(p + 0x98) = 0x10B; // PE32
            Expect(failures, CursorClaim.FindImportSlots(module, unchecked((nint)target)).Count == 0,
                "an image that is not PE32+ has no slot");
        }
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("cursor claim, " + what);
    }
}
