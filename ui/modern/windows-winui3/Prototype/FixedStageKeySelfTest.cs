// The checks of the inputs of a Fixed nails stage draw (FixedStageKey) that need no UI: two keys built from the same values are the
// same, and a change of one input makes them differ. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Prototype;

internal static class FixedStageKeySelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSameValues(failures);
        CheckMinDistance(failures);
        CheckOffset(failures);
        CheckNailCount(failures);
        CheckOutline(failures);
        CheckArea(failures);
    }

    // Keys built from the same values, with arrays that are not the same objects, are the same.
    private static void CheckSameValues(List<string> failures) =>
        Expect(failures, Key(Square()).SameAs(Key(Square())), "two keys built from the same values must be the same");

    // A different minimum distance makes the keys differ.
    private static void CheckMinDistance(List<string> failures) =>
        Expect(failures, !Key(Square()).SameAs(Key(Square(), minDistanceMm: 3)), "a different minimum distance must make the keys differ");

    // A different offset in x makes the keys differ.
    private static void CheckOffset(List<string> failures) =>
        Expect(failures, !Key(Square()).SameAs(Key(Square(), offsetX: 1)), "a different offset must make the keys differ");

    // One nail more makes the keys differ.
    private static void CheckNailCount(List<string> failures) =>
        Expect(failures, !Key(Square()).SameAs(Key(Square(), nails: 2)), "one nail more must make the keys differ");

    // A changed outline value makes the keys differ.
    private static void CheckOutline(List<string> failures) =>
        Expect(failures, !Key(Square()).SameAs(Key(Square(), outlineX: -4)), "a changed outline must make the keys differ");

    // A null area differs from an area, and two null areas are the same.
    private static void CheckArea(List<string> failures)
    {
        Expect(failures, !Key(Square()).SameAs(Key(null)), "a null area must differ from an area");
        Expect(failures, Key(null).SameAs(Key(null)), "two null areas must be the same");
    }

    // The key of a 10 mm square support with one nail. Each argument changes one input of it.
    private static FixedStageKey Key((double X, double Y)[]? area, double offsetX = 0, double minDistanceMm = 2,
                                     double outlineX = -5, int nails = 1) =>
        new(1, "#ffffff", new[] { outlineX, -5.0, 5.0, -5.0, 5.0, 5.0, -5.0, 5.0 }, false, NailingAreaHandles.Free, area,
            (offsetX, 0), minDistanceMm, true, Enumerable.Range(1, nails).Select(id => new LayoutNailMm(id, id, 0, 3)).ToArray());

    // A new 10 mm square area, centered on the origin, on each call.
    private static (double X, double Y)[] Square() => new[] { (-5.0, -5.0), (5.0, -5.0), (5.0, 5.0), (-5.0, 5.0) };

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("fixed stage key, " + what);
    }
}
