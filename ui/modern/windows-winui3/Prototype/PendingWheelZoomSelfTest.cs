// The checks of the pending wheel turns (PendingWheelZoom) that need no UI: the turns before a take are summed, the anchor is the
// one of the last turn, a take clears the turns, and a turn of 0 is nothing. Called by Settings.SelfTest. Each failing check is
// added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class PendingWheelZoomSelfTest
{
    internal static void Run(List<string> failures)
    {
        var pending = new PendingWheelZoom();
        Expect(failures, !pending.Take(out _, out _), "an empty queue gives no turn");
        pending.Add(120, (1, 2));
        pending.Add(-40, (3, 4));
        bool taken = pending.Take(out int delta, out (double X, double Y) anchor);
        Expect(failures, taken && delta == 80, "turns are summed");
        Expect(failures, anchor.X == 3 && anchor.Y == 4, "the anchor is the one of the last turn");
        Expect(failures, !pending.Take(out _, out _), "a take clears the turns");
        pending.Add(0, (5, 6));
        Expect(failures, !pending.Take(out _, out _), "a turn of 0 is nothing");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("pending wheel zoom, " + what);
    }
}
