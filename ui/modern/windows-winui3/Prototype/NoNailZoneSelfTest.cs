// The checks of the zone where no nail fits (NoNailZone) that need no UI: a point 1 mm inside a 10 mm square support is in the
// zone when the nailing area covers it, a point 5 mm inside is not, a point outside the support is not, the zone is the band
// 2 mm wide inside the outline, and the nailing area moves with the layout offset, and a window keeps the cells inside it. Called by Settings.SelfTest. Each failing
// check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal static class NoNailZoneSelfTest
{
    // The minimum distance of the checks, in mm.
    private const double MinDistance = 2;

    // A 10 mm square support centred on the origin, and a nailing area that covers all of it.
    private static readonly SupportOutlineMm Support = new(new[] { (-5.0, -5.0), (5.0, -5.0), (5.0, 5.0), (-5.0, 5.0) });
    private static readonly SupportOutlineMm Covering = new(new[] { (-10.0, -10.0), (10.0, -10.0), (10.0, 10.0), (-10.0, 10.0) });

    // The right half of the covering area: x from 0 to 10 mm.
    private static readonly SupportOutlineMm RightHalf = new(new[] { (0.0, -10.0), (10.0, -10.0), (10.0, 10.0), (0.0, 10.0) });

    // A window that holds every cell: no cell is cut.
    private static readonly (double Left, double Bottom, double Right, double Top) Everywhere =
        (double.NegativeInfinity, double.NegativeInfinity, double.PositiveInfinity, double.PositiveInfinity);

    internal static void Run(List<string> failures)
    {
        CheckInsideBand(failures);
        CheckDeeperInside(failures);
        CheckOutsideSupport(failures);
        CheckOutsideArea(failures);
        CheckBandArea(failures);
        CheckAreaMovesWithOffset(failures);
        CheckNoMinDistance(failures);
        CheckWindow(failures);
    }

    // A point 1 mm inside the support, in the nailing area, is closer than 2 mm to the outline: it is in the zone.
    private static void CheckInsideBand(List<string> failures) =>
        Expect(failures, NoNailZone.Contains(Support, Covering, MinDistance, -4, 0),
            "a point 1 mm inside the support must be in the zone when the nailing area covers it");

    // A point 5 mm inside the support is farther than 2 mm from the outline: it is not in the zone.
    private static void CheckDeeperInside(List<string> failures) =>
        Expect(failures, !NoNailZone.Contains(Support, Covering, MinDistance, 0, 0),
            "a point 5 mm inside the support must not be in the zone");

    // A point outside the support is not in the zone, even when the nailing area covers it.
    private static void CheckOutsideSupport(List<string> failures) =>
        Expect(failures, !NoNailZone.Contains(Support, Covering, MinDistance, -6, 0),
            "a point outside the support must not be in the zone");

    // A point 1 mm inside the support but outside the nailing area is not in the zone.
    private static void CheckOutsideArea(List<string> failures) =>
        Expect(failures, !NoNailZone.Contains(Support, RightHalf, MinDistance, -4, 0),
            "a point outside the nailing area must not be in the zone");

    // The band of 2 mm inside a 10 mm square is 100 - 6 * 6 = 64 mm2. The cells of 1 mm count when their centres are in the zone.
    private static void CheckBandArea(List<string> failures)
    {
        double area = 0;
        foreach (var rectangle in NoNailZone.Rectangles(Support, Covering, MinDistance, 1, Everywhere))
            area += rectangle.Width * rectangle.Height;
        Expect(failures, Math.Abs(area - 64) < 1e-9, "the zone of a 10 mm square with a 2 mm minimum distance must cover 64 mm2");
    }

    // The right half moved by -6 mm in x covers x from -6 to 4 mm, so the point 1 mm inside the support is in the zone.
    private static void CheckAreaMovesWithOffset(List<string> failures)
    {
        SupportOutlineMm moved = NoNailZone.Moved(RightHalf, (-6, 0));
        Expect(failures, NoNailZone.Contains(Support, moved, MinDistance, -4, 0),
            "the nailing area must move with the layout offset");
    }

    // A minimum distance of zero gives no zone.
    private static void CheckNoMinDistance(List<string> failures) =>
        Expect(failures, NoNailZone.Rectangles(Support, Covering, 0, 1, Everywhere).Count == 0 && !NoNailZone.Contains(Support, Covering, 0, -4, 0),
            "a minimum distance of zero must give no zone");

    // A window of 5 mm by 10 mm at the left of the square keeps the cells whose centres lie in it: 32 of them are in the zone.
    private static void CheckWindow(List<string> failures)
    {
        double area = 0;
        foreach (var rectangle in NoNailZone.Rectangles(Support, Covering, MinDistance, 1, (-5, -5, 0, 5)))
            area += rectangle.Width * rectangle.Height;
        Expect(failures, Math.Abs(area - 32) < 1e-9, "a window must keep the cells whose centres lie in it");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("no nail zone, " + what);
    }
}
