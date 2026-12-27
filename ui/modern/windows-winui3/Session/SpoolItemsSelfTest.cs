// The length of a spool is stored in millimetres as typed in metres: 0.1 m is 100 mm, and the digits of a typed length are kept
// (no rounding). Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Session;

internal static class SpoolItemsSelfTest
{
    internal static void Run(List<string> failures)
    {
        Expect(failures, SpoolItems.LengthMmOf(0.1) == 100, "0.1 m is not stored as 100 mm");
        Expect(failures, SpoolItems.LengthMmOf(1000) == 1000000, "1000 m is not stored as 1000000 mm");
        Expect(failures, Math.Abs(SpoolItems.LengthMmOf(1.2345678) - 1234.5678) < 1e-9,
               "the typed length 1.2345678 m is not stored as 1234.5678 mm");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
