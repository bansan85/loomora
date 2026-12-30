// The checks of the zone where no nail fits (NoNailZone) that need no UI: a point 1 mm inside a 10 mm square support is in the
// zone when the nailing area covers it, a point 5 mm inside is not, a point outside the support is not, the zone is the band
// 2 mm wide inside the outline, the nailing area moves with the layout offset, a window keeps the cells inside it, and the
// rectangles of a window cover the cells the per-cell rule (Contains) puts in the zone. The photograph area of the String stage
// follows the size, the position and the crop of the placement, and the solid rings of a String hold while only the placement changes.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class NoNailZoneSelfTest
{
    // The minimum distance of the checks, in mm.
    private const double MinDistance = 2;

    // A 10 mm square support centered on the origin, and a nailing area that covers all of it.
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
        CheckCellsFollowContains(failures);
        CheckPhotographAreaFollowsSize(failures);
        CheckPhotographAreaFollowsPosition(failures);
        CheckPhotographAreaFollowsCrop(failures);
        CheckSolidRingsKeptOnPlacement(failures);
    }

    // The crop is the part of the image the String uses, as fractions of the image from its top left corner. The photograph area is the
    // image cut to the crop: the left half of a 100 mm image on a 100 mm support is from -50 to 0 mm.
    private static void CheckPhotographAreaFollowsCrop(List<string> failures)
    {
        Expect(failures, SameBox(PhotographAreaOf(new PlacementCrop(0, 0, 0.5, 1)), -50, -50, 0, 50),
            "the photograph area must be cut to the crop: the left half of the image is from -50 to 0 mm");
        Expect(failures, SameBox(PhotographAreaOf(new PlacementCrop(0.25, 0, 0.5, 1)), -25, -50, 25, 50),
            "the photograph area must follow the crop when it moves: the middle half is from -25 to 25 mm");
        Expect(failures, SameBox(PhotographAreaOf(new PlacementCrop(0, 0, 1, 0.5)), -50, 0, 50, 50),
            "the photograph area must be cut to the crop in y: the top half of the image is from 0 to 50 mm");
        Expect(failures, SameBox(PhotographAreaOf(new PlacementCrop(-0.5, -0.5, 2, 2)), -50, -50, 50, 50),
            "a crop larger than the image must keep the image area, as the uncovered part gives no nail");
        Expect(failures, PhotographAreaOf(new PlacementCrop(2, 0, 0.5, 1)) == null,
            "a crop outside the image must give no photograph area");
    }

    // The photograph area of a 100 mm image on a 100 mm support at 100 %, centered, with the crop given.
    private static SupportOutlineMm? PhotographAreaOf(PlacementCrop crop) =>
        StringStage.ImageRectangleMm(new StringPlacement(100, new PlacementPoint(0, 0), crop), (100, 100), (100, 100));

    // Whether the outline is the rectangle of the given left, bottom, right and top, in mm. A null outline is not a rectangle.
    private static bool SameBox(SupportOutlineMm? area, double left, double bottom, double right, double top) =>
        area is { Points.Count: > 0 } && Math.Abs(area.Points.Min(p => p.X) - left) < 1e-9
        && Math.Abs(area.Points.Min(p => p.Y) - bottom) < 1e-9 && Math.Abs(area.Points.Max(p => p.X) - right) < 1e-9
        && Math.Abs(area.Points.Max(p => p.Y) - top) < 1e-9;

    // A 100 mm square image on a 100 mm square support: at 100 % its area is 100 mm wide, at 50 % it is 50 mm wide.
    private static void CheckPhotographAreaFollowsSize(List<string> failures)
    {
        double full = PhotographWidth(new StringPlacement(100, new PlacementPoint(0, 0), FullCrop));
        double half = PhotographWidth(new StringPlacement(50, new PlacementPoint(0, 0), FullCrop));
        Expect(failures, Math.Abs(full - 100) < 1e-9 && Math.Abs(half - 50) < 1e-9,
            "the photograph area must follow the size of the placement: 100 mm at 100 %, 50 mm at 50 %");
    }

    // A pan of 10 % of the width moves the area by 10 mm in x, its size kept.
    private static void CheckPhotographAreaFollowsPosition(List<string> failures)
    {
        SupportOutlineMm moved = StringStage.ImageRectangleMm(new StringPlacement(100, new PlacementPoint(0.1, 0), FullCrop),
            (100, 100), (100, 100))!;
        (double minX, double maxX) = XRangeOf(moved);
        Expect(failures, Math.Abs((minX + maxX) / 2 - 10) < 1e-9 && Math.Abs(maxX - minX - 100) < 1e-9,
            "the photograph area must follow the position of the placement: a pan of 10 % moves it 10 mm");
    }

    // The solid rings of a String stay valid while only its placement changes (they are read again for the new placement), and
    // they are not valid once its image, its adjustments or its support change.
    private static void CheckSolidRingsKeptOnPlacement(List<string> failures)
    {
        AnchoredRunKey shown = BandKey(new StringPlacement(100, new PlacementPoint(0, 0), FullCrop), Frame);
        Expect(failures, StringStage.SameBandSource(shown, BandKey(new StringPlacement(50, new PlacementPoint(0.2, 0), FullCrop), Frame)),
            "the solid rings must be kept while only the placement changes");
        Expect(failures, !StringStage.SameBandSource(shown, BandKey(shown.Placement, new FrameInfo(2, "Other", false, 100, 100,
                   Array.Empty<double>(), "#ffffff", "{}"))),
            "the solid rings must not be kept for another support");
        Expect(failures, !StringStage.SameBandSource(shown, shown with { Adjustments = new ImageAdjustments(10, 0, 1, 0, null, false, false, "auto") }),
            "the solid rings must not be kept when the adjustments change");
        Expect(failures, !StringStage.SameBandSource(shown, shown with { Source = new AnchoredSource(1, 9, 3) }),
            "the solid rings must not be kept for another image");
        // A read of the project makes new FrameInfo objects: the same support read again keeps its rings, a change of its box does not.
        var reread = new FrameInfo(Frame.Id, Frame.Name, false, Frame.WidthMm, Frame.HeightMm, Frame.Outline, Frame.Background, Frame.Json);
        Expect(failures, StringStage.SameBandSource(shown, BandKey(shown.Placement, reread)),
            "the solid rings must be kept for the same support read again");
        var resized = new FrameInfo(Frame.Id, Frame.Name, false, Frame.WidthMm + 10, Frame.HeightMm, Frame.Outline, Frame.Background, Frame.Json);
        Expect(failures, !StringStage.SameBandSource(shown, BandKey(shown.Placement, resized)),
            "the solid rings must not be kept when the box of the support changes");
    }

    private static readonly PlacementCrop FullCrop = new PlacementCrop(0, 0, 1, 1);

    // The width of the photograph area of a 100 mm image on a 100 mm support, from its outline.
    private static double PhotographWidth(StringPlacement placement)
    {
        (double minX, double maxX) = XRangeOf(StringStage.ImageRectangleMm(placement, (100, 100), (100, 100))!);
        return maxX - minX;
    }

    private static (double Min, double Max) XRangeOf(SupportOutlineMm area)
    {
        double min = double.MaxValue;
        double max = double.MinValue;
        foreach ((double x, double _) in area.Points)
        {
            min = Math.Min(min, x);
            max = Math.Max(max, x);
        }
        return (min, max);
    }

    private static readonly FrameInfo Frame = new FrameInfo(1, "Support", false, 100, 100, Array.Empty<double>(), "#ffffff", "{}");

    private static AnchoredRunKey BandKey(StringPlacement placement, FrameInfo frame) => new AnchoredRunKey(
        new AnchoredSource(5, 6, 7), new ImageGeometry(0, false, false),
        new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto"), placement, frame);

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

    // The band of 2 mm inside a 10 mm square is 100 - 6 * 6 = 64 mm2. The cells of 1 mm count when their centers are in the zone.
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

    // A window of 5 mm by 10 mm at the left of the square keeps the cells whose centers lie in it: 32 of them are in the zone.
    private static void CheckWindow(List<string> failures)
    {
        double area = 0;
        foreach (var rectangle in NoNailZone.Rectangles(Support, Covering, MinDistance, 1, (-5, -5, 0, 5)))
            area += rectangle.Width * rectangle.Height;
        Expect(failures, Math.Abs(area - 32) < 1e-9, "a window must keep the cells whose centers lie in it");
    }

    // An irregular outline on whole millimeters, and a nailing area that covers its box. No cell center (x.5) lies on an edge, so
    // the checks have no tie at the boundary.
    private static readonly SupportOutlineMm Irregular = new(new[]
    {
        (11.0, 6.0), (7.0, 4.0), (2.0, 8.0), (-3.0, 10.0), (-7.0, 7.0), (-13.0, 7.0), (-12.0, 2.0), (-13.0, -5.0), (10.0, -9.0), (12.0, -2.0),
    });
    private static readonly SupportOutlineMm Broad = new(new[] { (-12.0, -10.0), (12.0, -10.0), (12.0, 10.0), (-12.0, 10.0) });

    // The rectangles cover exactly the cells whose centers the per-cell rule (Contains) puts in the zone. The windows are on whole
    // millimeters: the whole box, the middle, and a window that crosses the outline. The minimum distance of 25 mm reaches every
    // edge, as a high zoom does.
    private static void CheckCellsFollowContains(List<string> failures)
    {
        var windows = new[] { (-12.0, -10.0, 12.0, 10.0), (-3.0, -2.0, 6.0, 5.0), (4.0, -9.0, 14.0, 0.0) };
        foreach (var window in windows)
            foreach (double minDistance in new[] { 3.0, 25.0 })
            {
                var covered = new HashSet<(int, int)>();
                foreach (var rectangle in NoNailZone.Rectangles(Irregular, Broad, minDistance, 1, window))
                    for (int column = (int)rectangle.X; column < rectangle.X + rectangle.Width; column++)
                        covered.Add((column, (int)rectangle.Y));
                var expected = new HashSet<(int, int)>();
                for (int column = (int)window.Item1; column < window.Item3; column++)
                    for (int row = (int)window.Item2; row < window.Item4; row++)
                        if (NoNailZone.Contains(Irregular, Broad, minDistance, column + 0.5, row + 0.5))
                            expected.Add((column, row));
                Expect(failures, covered.SetEquals(expected),
                    "the rectangles of a window must cover the cells that the per-cell rule puts in the zone");
            }
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("no nail zone, " + what);
    }
}
