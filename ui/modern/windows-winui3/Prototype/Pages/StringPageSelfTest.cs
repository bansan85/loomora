// The checks of the String page: the sub-tabs, the default name of a new String, the reason Start is
// disabled, the sets of an image, the nail sources of a String, the support and the image a new String starts with, the
// anchored count text, the orientation of the String stage, the stored pan of the image, the typed limits of a new String,
// the order of the rail, the rail beside the stage, the one stage of the sub-tabs, the parts of a row of the list and the ids of
// its menu items, the anchored
// nails of the stage, the key that keeps them, the image shown under a path, the no-nail zone of the stage and the rings of a solid
// shape. The order, stage and image checks build a page without a window, the others need no UI.
// Called by Settings.SelfTest.
// Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Threading;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class StringPageSelfTest
{
    private const string NameReason = "Enter a name for the String first.";
    private const string SupportReason = "Choose a support first.";
    private const string ImageReason = "Choose an image first.";
    private const string SpoolReason = "Choose a spool first.";
    private const string AnchoredNeededReason = "Choose an anchored nail set.";
    private const string RefusedParameters = "The line count is out of range.";

    internal static void Run(List<string> failures)
    {
        CheckTabs(failures);
        CheckDefaultName(failures);
        CheckStartRefusal(failures);
        CheckReadyTextOfRun(failures);
        CheckRunButton(failures);
        CheckAutoSaveDecision(failures);
        CheckStartNeedsPrompt(failures);
        CheckUnsavedText(failures);
        CheckRunPanelLayout(failures);
        CheckLowerResolutionUsed(failures);
        CheckOwnHandlerButtonsNoNotice(failures);
        CheckWeavingStrategy(failures);
        CheckAnchoredSetsOfImage(failures);
        CheckChoiceForcesOtherNoNails(failures);
        CheckNoNailsKeepsOtherSet(failures);
        CheckSupportChangeSelectsItsSet(failures);
        CheckImageChangeSelectsItsSet(failures);
        CheckBothNoNailsRefused(failures);
        CheckSupportAndImageTakeOneSource(failures);
        CheckAnchoredBoxWhenNoSet(failures);
        CheckSolidImageTakesAnchoredSet(failures);
        CheckSolidImageWithoutAnchoredSetRefused(failures);
        CheckAnchoredNoNailsReason(failures);
        CheckSoleSupportAndImage(failures);
        CheckAnchoredCountText(failures);
        CheckStageOrientation(failures);
        CheckPanUp(failures);
        CheckFillControlRemoved(failures);
        CheckStartNailNeedsFixedSet(failures);
        CheckTypedLimitsKept(failures);
        CheckAnchoredBlockAfterImage(failures);
        CheckStringRows(failures);
        CheckStringMenuIds(failures);
        CheckRailBesideStage(failures);
        CheckStageEditableOnTabs(failures);
        CheckOneStage(failures);
        CheckShowStringsBox(failures);
        CheckImageShownWithPath(failures);
        CheckAnchoredNailsSource(failures);
        CheckAnchoredNailsLayout(failures);
        CheckCoverGray(failures);
        CheckAnchoredRequestBox(failures);
        CheckNoNailAreaChoice(failures);
        CheckSolidRingAreas(failures);
        CheckSolidHoleOutOfZone(failures);
        CheckFixedAreaMovedByOffset(failures);
        CheckImageRectangle(failures);
        CheckAnchoredRunKey(failures);
        CheckPlacedCount(failures);
        CheckListCancelsAnchoredRun(failures);
        CheckRunTimersStopOnUnload(failures);
    }

    // The image stays shown when a path is drawn on the stage: the strings go over it, so the image is what they are checked against.
    private static void CheckImageShownWithPath(List<string> failures)
    {
        var page = new StringPage();
        if (page.FindName("Stage") is not JobStage stage
            || stage.FindName("ImageBorder") is not Microsoft.UI.Xaml.Controls.Border image)
        {
            failures.Add("string page, the stage and its image border must exist");
            return;
        }
        var strings = new List<(double Ax, double Ay, double Bx, double By)> { (0, 0, 10, 10) };
        stage.SetPath(new PathView(strings, null, null, 0, 1, null));
        Expect(failures, image.Visibility == Microsoft.UI.Xaml.Visibility.Visible,
            "the image must stay visible when a path is drawn on the stage");
    }

    // The anchored nails show on the String stage only when the String holds an anchored set and no fixed set, with an image and a
    // support to place them on.
    private static void CheckAnchoredNailsSource(List<string> failures)
    {
        AnchoredSource? shown = StringStage.AnchoredSourceOf(3, null, 7, 5);
        Expect(failures, shown is { Set: 3, Image: 7, Support: 5 },
            "a String with an anchored set, an image and a support must show its anchored nails");
        Expect(failures, StringStage.AnchoredSourceOf(null, null, 7, 5) == null,
            "a String without an anchored set must show no anchored nail");
        Expect(failures, StringStage.AnchoredSourceOf(3, 4, 7, 5) == null,
            "a String with a fixed nail set must show no anchored nail");
        Expect(failures, StringStage.AnchoredSourceOf(3, null, null, 5) == null,
            "a String without an image must show no anchored nail");
        Expect(failures, StringStage.AnchoredSourceOf(3, null, 7, null) == null,
            "a String without a support must show no anchored nail");
    }

    // A nail of a run is drawn as a fixed nail is: its id, its center in mm and its diameter, in the order of the run.
    private static void CheckAnchoredNailsLayout(List<string> failures)
    {
        var nails = new[]
        {
            new Native.LoomoraNail { Id = 3, X = 1.5, Y = -2, Diameter = 4 },
            new Native.LoomoraNail { Id = 4, X = 0, Y = 7.25, Diameter = 4 },
        };
        List<LayoutNailMm> layout = StringStage.LayoutNailsOf(nails);
        Expect(failures, layout.Count == 2, "every nail of an anchored run must be drawn");
        Expect(failures, layout.Count == 2 && layout[0] == new LayoutNailMm(3, 1.5, -2, 4) && layout[1] == new LayoutNailMm(4, 0, 7.25, 4),
            "an anchored nail must keep its id, its center in mm and its diameter");
    }

    // The anchored nails stay on the stage while the inputs of their run hold: the same set, image, support, frame, geometry,
    // adjustments and placement. Any other input, and a missing key, starts a run.
    private static void CheckAnchoredRunKey(List<string> failures)
    {
        var frame = new FrameInfo(5, "Support", false, 40, 20, Array.Empty<double>(), "#ffffff", "{}");
        AnchoredRunKey key = AnchoredKeyOf(frame);
        Expect(failures, StringStage.SameAnchoredRun(key, AnchoredKeyOf(frame)),
            "a run with the same inputs must keep the anchored nails on the stage");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Source = new AnchoredSource(4, 7, 5) }),
            "a change of the anchored set must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Source = new AnchoredSource(3, 8, 5) }),
            "a change of the image must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Source = new AnchoredSource(3, 7, 6) }),
            "a change of the support must start a run");
        Expect(failures, StringStage.SameAnchoredRun(key, key with { Frame = new FrameInfo(5, "Support", false, 40, 20,
                Array.Empty<double>(), "#ffffff", "{}") }),
            "a new read of the same support from the project must keep the run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Frame = new FrameInfo(5, "Support", false, 40, 20,
                new double[] { 0, 0, 10, 0, 10, 10 }, "#ffffff", "{}") }),
            "a change of the outline of the support must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Frame = new FrameInfo(5, "Support", false, 41, 20,
                Array.Empty<double>(), "#ffffff", "{}") }),
            "a change of the size of the support must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Geometry = new ImageGeometry(90, false, false) }),
            "a change of the rotation of the image must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Adjustments = key.Adjustments with { Brightness = 0.5 } }),
            "a change of an adjustment of the image must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Placement = key.Placement with { ZoomPercent = 120 } }),
            "a change of the zoom of the image must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, key with { Placement = key.Placement with { Pan = new PlacementPoint(1, 0) } }),
            "a change of the pan of the image must start a run");
        Expect(failures, !StringStage.SameAnchoredRun(key, null),
            "a String without a key must run again, so that its reason is shown");
        Expect(failures, !StringStage.SameAnchoredRun(null, key), "nothing on the stage must not be the same run as a key");
    }

    // The count under the stage is the number of nails drawn by the anchored run of the inputs now shown: none when those inputs have no run.
    private static void CheckPlacedCount(List<string> failures)
    {
        var frame = new FrameInfo(5, "Support", false, 40, 20, Array.Empty<double>(), "#ffffff", "{}");
        AnchoredRunKey key = AnchoredKeyOf(frame);
        var nails = new List<LayoutNailMm> { new LayoutNailMm(3, 1.5, -2, 4), new LayoutNailMm(4, 0, 7.25, 4) };
        (AnchoredRunKey Key, List<LayoutNailMm> Nails)? shown = (key, nails);
        Expect(failures, StringStage.PlacedCountOf(shown, AnchoredKeyOf(frame)) == 2,
            "the count must be the number of nails drawn by the run of the same inputs");
        Expect(failures, StringStage.PlacedCountOf(shown, key with { Placement = key.Placement with { ZoomPercent = 120 } }) == 0,
            "the count must be 0 once the inputs change, since the nails drawn are not those of the inputs now shown");
        Expect(failures, StringStage.PlacedCountOf(null, key) == 0, "the count must be 0 when no run has placed nails");
        // The project is read again while the run is in progress: the same support is a new object, and the nails stay counted.
        Expect(failures, StringStage.PlacedCountOf(shown, key with { Frame = new FrameInfo(5, "Support", false, 40, 20,
                   Array.Empty<double>(), "#ffffff", "{}") }) == 2,
            "the count must hold when the project is read again, for the same support");
    }

    // Leaving the editor cancels the anchored run in progress, so the session is free once that run ends.
    private static void CheckListCancelsAnchoredRun(List<string> failures)
    {
        var page = new StringPage();
        var cancel = (CancellationTokenSource)typeof(StringPage)
            .GetField("_anchoredCancel", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(page)!;
        page.ShowList();
        Expect(failures, cancel.IsCancellationRequested, "leaving the String editor must cancel the anchored run in progress");
    }

    // The run timers stop when the page unloads, and a preview tick after the unload does nothing: a tick that finds a refresh in
    // progress would otherwise ask for another one.
    private static void CheckRunTimersStopOnUnload(List<string> failures)
    {
        const BindingFlags instance = BindingFlags.Instance | BindingFlags.NonPublic;
        var page = new StringPage();
        var previewTimer = (Microsoft.UI.Dispatching.DispatcherQueueTimer)typeof(StringPage)
            .GetField("_previewTimer", instance)!.GetValue(page)!;
        var validateTimer = (Microsoft.UI.Dispatching.DispatcherQueueTimer)typeof(StringPage)
            .GetField("_validateTimer", instance)!.GetValue(page)!;
        previewTimer.Start();
        validateTimer.Start();
        typeof(StringPage).GetMethod("RunPage_Unloaded", instance)!
            .Invoke(page, new object?[] { page, new Microsoft.UI.Xaml.RoutedEventArgs() });
        Expect(failures, !previewTimer.IsRunning && !validateTimer.IsRunning, "the run timers must stop when the page unloads");

        typeof(StringPage).GetField("_previewBusy", instance)!.SetValue(page, true);
        typeof(StringPage).GetField("_previewAgain", instance)!.SetValue(page, false);
        typeof(StringPage).GetMethod("PreviewTimer_Tick", instance)!.Invoke(page, new object?[] { previewTimer, null });
        bool previewAgain = (bool)typeof(StringPage).GetField("_previewAgain", instance)!.GetValue(page)!;
        Expect(failures, !previewAgain, "a preview tick after the unload must do nothing");
    }

    // The key of a run with the given support frame: the set 3 and the image 7 of the support 5, at 100 % with no pan or crop.
    private static AnchoredRunKey AnchoredKeyOf(FrameInfo frame) => new AnchoredRunKey(new AnchoredSource(3, 7, 5),
        new ImageGeometry(0, false, false), new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto"),
        new StringPlacement(100, new PlacementPoint(0, 0), new PlacementCrop(0, 0, 1, 1)), frame);

    // The gray of a target is cut to the proportions of the support box, centered, so the run does not stretch it over the box. A gray
    // of the box's proportions keeps all its pixels.
    private static void CheckCoverGray(List<string> failures)
    {
        var wide = new PlacementGray(new byte[] { 0, 1, 2, 3, 4, 5, 6, 7 }, 4, 2);
        PlacementGray cut = StringStage.CoverGrayOf(wide, 1, 1);
        Expect(failures, cut.Width == 2 && cut.Height == 2 && cut.Luma.SequenceEqual(new byte[] { 1, 2, 5, 6 }),
            "a gray wider than its box must keep the centered columns of the box's proportions");

        var tall = new PlacementGray(new byte[] { 0, 1, 2, 3, 4, 5, 6, 7 }, 2, 4);
        PlacementGray upright = StringStage.CoverGrayOf(tall, 1, 1);
        Expect(failures, upright.Width == 2 && upright.Height == 2 && upright.Luma.SequenceEqual(new byte[] { 2, 3, 4, 5 }),
            "a gray taller than its box must keep the centered rows of the box's proportions");

        var square = new PlacementGray(new byte[16], 4, 4);
        for (int i = 0; i < square.Luma.Length; i++)
            square.Luma[i] = (byte)i;
        PlacementGray band = StringStage.CoverGrayOf(square, 2, 1);
        Expect(failures, band.Width == 4 && band.Height == 2 && band.Luma.SequenceEqual(new byte[] { 4, 5, 6, 7, 8, 9, 10, 11 }),
            "a gray of 4 by 4 over a box of 2 by 1 must keep its middle two rows");

        PlacementGray same = StringStage.CoverGrayOf(wide, 2, 1);
        Expect(failures, same.Width == 4 && same.Height == 2 && same.Luma.SequenceEqual(wide.Luma),
            "a gray of the box's proportions must keep all its pixels");
    }

    // The request of an anchored run is placed in the box of its support, on its outline, with the gray it is given.
    private static void CheckAnchoredRequestBox(List<string> failures)
    {
        var frame = new FrameInfo(5, "Rectangle", false, 40, 20, new double[] { -20, -10, 20, -10, 20, 10, -20, 10 }, "#4A90D9", "{}");
        var rules = new AnchoredRules(ComputeNailsParams.Default with { Placement = JobsEntry.PlacementEdge }, 2, 1.5);
        var gray = new PlacementGray(new byte[4], 2, 2);
        PlacementRequest request = StringStage.AnchoredRequestOf(rules, frame, 7, null, gray);
        Expect(failures, Near(request.WidthMm, 40) && Near(request.HeightMm, 20),
            "an anchored run must be placed in the box of its support");
        Expect(failures, request.Outline.SequenceEqual(frame.Outline) && ReferenceEquals(request.Gray, gray),
            "an anchored run must use the outline of its support and the gray it is given");
    }

    // The no-nail zone of a String is cut from the nailing area of its fixed set, from the image rectangle of a photograph or the solid
    // shapes of a solid-shape image with an anchored set, and from nothing else: no image, no support or no set gives none.
    private static void CheckNoNailAreaChoice(List<string> failures)
    {
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, null, 3, null)) == NoNailArea.NailingArea,
            "a String with a fixed nail set, an image and a support must cut its no-nail zone from the nailing area of the set");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "solid_shapes", 3, null)) == NoNailArea.NailingArea,
            "a fixed nail set must keep its no-nail zone whatever the kind of its image");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "photograph", 3, 4)) == NoNailArea.NailingArea,
            "a String with a fixed nail set must cut its no-nail zone from the nailing area, not from the image");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "photograph", null, 3)) == NoNailArea.ImageRectangle,
            "a photograph with an anchored set must cut its no-nail zone from the image rectangle");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "solid_shapes", null, 3)) == NoNailArea.SolidShapes,
            "a solid-shape image with an anchored set must cut its no-nail zone from its solid shapes");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "solid_shapes", null, null)) == NoNailArea.None,
            "a solid-shape image with no anchored set must give no no-nail zone");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, null, null, 3)) == NoNailArea.None,
            "an image of unknown type must give no no-nail zone");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, null, null, 3, null)) == NoNailArea.None,
            "a String without an image must give no no-nail zone, even with a fixed nail set");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(null, 7, "photograph", 3, null)) == NoNailArea.None,
            "a String without a support must give no no-nail zone");
        Expect(failures, StringStage.NoNailAreaOf(new NoNailRefs(5, 7, "photograph", null, null)) == NoNailArea.None,
            "a String with neither a fixed nor an anchored nail set must give no no-nail zone");
    }

    // The rings of a solid shape are one area each, so a hole is an area of its own. A ring that runs past the points, has fewer than three
    // points or has an unknown kind refuses all the rings, and a solid image with no ring has no areas.
    private static void CheckSolidRingAreas(List<string> failures)
    {
        var points = new List<(double X, double Y)>
        {
            (-10, -10), (10, -10), (10, 10), (-10, 10), (-9, -1), (-9, 1), (-7, 1), (-7, -1),
        };
        List<SupportOutlineMm>? areas = StringStage.RingAreasOf(points, new List<(long, long, int)> { (0, 4, 1), (4, 4, 2) });
        Expect(failures, areas is { Count: 2 } && areas[0].Points.Count == 4 && areas[1].Points.Count == 4,
            "a solid shape with a hole must give one area for its outer ring and one area for its hole");
        Expect(failures, StringStage.RingAreasOf(points, new List<(long, long, int)> { (0, 4, 3) }) == null,
            "a ring of an unknown kind must refuse the rings of the solid shapes");
        Expect(failures, StringStage.RingAreasOf(points, new List<(long, long, int)> { (0, 2, 1) }) == null,
            "a ring of fewer than three points must refuse the rings of the solid shapes");
        Expect(failures, StringStage.RingAreasOf(points, new List<(long, long, int)> { (6, 4, 1) }) == null,
            "a ring that runs past the points must refuse the rings of the solid shapes");
        Expect(failures, StringStage.RingAreasOf(points, new List<(long, long, int)>()) is { Count: 0 },
            "a solid image with no solid shape must give no areas, and no refusal");
    }

    // The zone of a solid shape leaves its hole out: a center inside the hole is not in the zone, and the cells around it are. The
    // minimum distance is 3 mm, so the hole lies in the band along the outline.
    private static void CheckSolidHoleOutOfZone(List<string> failures)
    {
        var support = new SupportOutlineMm(new[] { (-10.0, -10.0), (10.0, -10.0), (10.0, 10.0), (-10.0, 10.0) });
        var shape = new List<SupportOutlineMm>
        {
            new(new[] { (-10.0, -10.0), (10.0, -10.0), (10.0, 10.0), (-10.0, 10.0) }),
            new(new[] { (-9.0, -1.0), (-9.0, 1.0), (-7.0, 1.0), (-7.0, -1.0) }),
        };
        const double minDistance = 3;
        Expect(failures, NoNailZone.Contains(support, shape, minDistance, -9.5, 0),
            "a center in the solid part of a shape, near its outline, must be in the zone");
        Expect(failures, !NoNailZone.Contains(support, shape, minDistance, -8, 0),
            "a center inside the hole of a shape must not be in the zone");
        Expect(failures, NoNailZone.Contains(support, shape, minDistance, -8, 5),
            "a center beside the hole, in the solid part of a shape, must be in the zone");
        var window = (Left: -10.0, Bottom: -10.0, Right: 10.0, Top: 10.0);
        IReadOnlyList<(double X, double Y, double Width, double Height)> cells =
            NoNailZone.Rectangles(support, shape, minDistance, 1, window);
        Expect(failures, !Covers(cells, -8.5, -0.5) && Covers(cells, -9.5, -0.5) && Covers(cells, -8.5, 5.5),
            "the zone cut from a solid shape must leave its hole out and keep the solid cells near the outline");
    }

    // Whether a rectangle of the zone holds the point (x, y) strictly inside it.
    private static bool Covers(IReadOnlyList<(double X, double Y, double Width, double Height)> rectangles, double x, double y) =>
        rectangles.Any(r => r.X < x && x < r.X + r.Width && r.Y < y && y < r.Y + r.Height);

    // The nailing area of a fixed set is its shape moved by the offset of the set, and a set with no shape has none.
    private static void CheckFixedAreaMovedByOffset(List<string> failures)
    {
        Expect(failures, StringStage.FixedAreaOf(null, (0, 0)) == null,
            "a fixed set with no shape must have no nailing area for its no-nail zone");
        var circle = new ShapeSpec("Circle", 200, 200, new ShapeDetails());
        SupportOutlineMm? origin = StringStage.FixedAreaOf(circle, (0, 0));
        SupportOutlineMm? moved = StringStage.FixedAreaOf(circle, (10, -5));
        bool shifted = origin != null && moved != null && origin.Points.Count > 2 && origin.Points.Count == moved.Points.Count
            && origin.Points.Zip(moved.Points).All(pair => Near(pair.Second.X, pair.First.X + 10) && Near(pair.Second.Y, pair.First.Y - 5));
        Expect(failures, shifted, "the nailing area of a fixed set must be its shape moved by the offset of the set, point by point");
    }

    // The image rectangle is the image fitted in the support box, zoomed and centered at its pan (mm from the center, y up): a square image
    // at 100 % covers a square support, a wide image is fitted to the width, and an unknown canvas gives no rectangle.
    private static void CheckImageRectangle(List<string> failures)
    {
        var fill = new StringPlacement(100, new PlacementPoint(0, 0), new PlacementCrop(0, 0, 1, 1));
        Expect(failures, SameBounds(StringStage.ImageRectangleMm(fill, (10, 10), (200, 200)), -100, -100, 100, 100),
            "an image of the proportions of its support at 100 % must cover the support");
        Expect(failures, SameBounds(StringStage.ImageRectangleMm(fill, (100, 50), (200, 200)), -100, -50, 100, 50),
            "a wide image at 100 % must be fitted to the width of the support and centered");
        var zoomed = new StringPlacement(50, new PlacementPoint(0.25, -0.5), new PlacementCrop(0, 0, 1, 1));
        Expect(failures, SameBounds(StringStage.ImageRectangleMm(zoomed, (100, 50), (200, 200)), -25, -50, 75, 0),
            "an image at 50 % must be half its fitted size, moved by its pan, with y up");
        Expect(failures, StringStage.ImageRectangleMm(fill, (0, 0), (200, 200)) == null,
            "an image of unknown size must give no image rectangle");
    }

    // Whether an outline is the rectangle of the given left, bottom, right and top, in mm.
    private static bool SameBounds(SupportOutlineMm? outline, double left, double bottom, double right, double top)
    {
        if (outline == null || outline.Points.Count == 0)
            return false;
        return Near(outline.Points.Min(p => p.X), left) && Near(outline.Points.Min(p => p.Y), bottom)
            && Near(outline.Points.Max(p => p.X), right) && Near(outline.Points.Max(p => p.Y), top);
    }

    // The Show strings box sits under the stage. It starts checked and disabled, as no path is computed when the editor opens.
    private static void CheckShowStringsBox(List<string> failures)
    {
        var page = new StringPage();
        if (page.FindName("ShowStringsBox") is not Microsoft.UI.Xaml.Controls.CheckBox box)
        {
            failures.Add("string page, the Show strings check box must exist on the page");
            return;
        }
        Expect(failures, box.IsChecked == true && !box.IsEnabled,
            "the Show strings check box must start checked and disabled, as no path is computed yet");
        Expect(failures, (string?)box.Content == "Show strings"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(box) == "Show strings",
            "the Show strings check box must be labeled and named Show strings");
        Expect(failures, Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(box) == "string.show-strings-check",
            "the Show strings check box must have the id string.show-strings-check");
        Expect(failures, Microsoft.UI.Xaml.Automation.AutomationProperties.GetHelpText(box)
                         == "Shows or hides the strings over the image, to check them against the original image.",
            "the Show strings check box must explain what it shows, in its help text");
    }

    // The rail stands beside the stage from a page of 960 px, and goes under it on a narrower page, as the Supports editor does.
    // The rail is 340 px wide.
    private static void CheckRailBesideStage(List<string> failures)
    {
        Expect(failures, StringPage.RailWidth == 340, "the rail of the String editor must be 340 px wide");
        Expect(failures, StringPage.RailBesideStageAt(960), "the rail must stand beside the stage on a page of 960 px");
        Expect(failures, !StringPage.RailBesideStageAt(959.5), "the rail must go under the stage on a page narrower than 960 px");
        Expect(failures, StringPage.RailBesideStageAt(ShellWindow.DefaultWidth - ShellWindow.NavPaneOpenWidth),
            "the default window must leave a page of 960 px beside the open navigation pane");
    }

    // The one stage is editable on Data and Parameters, and read-only on Run, where the path is only looked at.
    private static void CheckStageEditableOnTabs(List<string> failures)
    {
        Expect(failures, StringPage.StageEditable(StringPage.Tab.Data), "the stage must be editable on the Data sub-tab");
        Expect(failures, StringPage.StageEditable(StringPage.Tab.Parameters), "the stage must be editable on the Parameters sub-tab");
        Expect(failures, !StringPage.StageEditable(StringPage.Tab.Run), "the stage must be read-only on the Run sub-tab");
    }

    // One stage serves the three sub-tabs: the stage of the Run sub-tab and its preview box are gone.
    private static void CheckOneStage(List<string> failures)
    {
        var page = new StringPage();
        Expect(failures, page.FindName("PathStage") == null && page.FindName("SinglePreview") == null,
            "the String editor must have one stage: no path stage and no preview box on the Run sub-tab");
        Expect(failures, page.FindName("Stage") is JobStage { StageId: "string.stage" },
            "the one stage of the String editor must keep the id string.stage");
    }

    // A row of the String list finds its support and its image in the lists of the project. A String whose support or image is
    // missing keeps its row with its name, and draws only the parts that exist: the outline of the support and the thumbnail.
    private static void CheckStringRows(List<string> failures)
    {
        var outline = new double[] { -100, -100, 100, -100, 100, 100, -100, 100 };
        var support = new SupportItem(5, "Circle", false, new ShapeSpec("Circle", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", "#4A90D9", outline);
        var blank = new SupportItem(6, "Blank", false, new ShapeSpec("Blank", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", "#4A90D9", Array.Empty<double>());
        var photo = new ImageItem(7, "Photo", "PNG");
        var supports = new[] { support, blank };
        var images = new[] { photo };

        StringRow whole = StringRow.Of(RowString(3, 5, 7), supports, images);
        Expect(failures, whole.Support == support && whole.Image == photo,
            "a String row must find its support and its image in the lists of the project");
        Expect(failures, whole.Outline is { Count: 4 },
            "a String row must draw the outline of its support, as the Supports rows do");
        Expect(failures, whole.Name == "Test" && whole.ToString() == "Test",
            "the only text of a String row must be the name of the String");
        Expect(failures, whole.ActionsId == "string.string3-actions-button",
            "the menu button of a String row must have the id string.string<N>-actions-button");
        Expect(failures, whole.ActionsName == "Edit or delete Test",
            "the menu button of a String row must be named Edit or delete <name>");

        StringRow noSupport = StringRow.Of(RowString(3, 42, 7), supports, images);
        Expect(failures, noSupport.Support == null && noSupport.Outline == null && noSupport.Image == photo,
            "a String whose support is missing must keep its row and draw no outline");
        StringRow noImage = StringRow.Of(RowString(3, 5, 42), supports, images);
        Expect(failures, noImage.Image == null && noImage.Thumbnail == null && noImage.Outline is { Count: 4 },
            "a String whose image is missing must keep its row and draw its support outline only");
        StringRow noOutline = StringRow.Of(RowString(3, 6, 7), supports, images);
        Expect(failures, noOutline.Outline == null && noOutline.Thumbnail == null,
            "a support without an outline must draw no outline, and an image without a thumbnail no thumbnail");
        StringRow neither = StringRow.Of(RowString(3, 42, 42), Array.Empty<SupportItem>(), Array.Empty<ImageItem>());
        Expect(failures, neither.Outline == null && neither.Thumbnail == null && neither.Name == "Test",
            "a String with neither a support nor an image must keep its row with its name only");
    }

    // The Edit and Delete items of a row carry the id of their String: string.string<N>-edit-menu-item and
    // string.string<N>-delete-menu-item, N the identifier of the String.
    private static void CheckStringMenuIds(List<string> failures)
    {
        Expect(failures, StringRow.ControlId(3, "edit-menu-item") == "string.string3-edit-menu-item",
            "the Edit item of the row of String 3 must have the id string.string3-edit-menu-item");
        Expect(failures, StringRow.ControlId(3, "delete-menu-item") == "string.string3-delete-menu-item",
            "the Delete item of the row of String 3 must have the id string.string3-delete-menu-item");
        Expect(failures, StringRow.ControlId(12, "edit-menu-item") == "string.string12-edit-menu-item",
            "the Edit item of the row of String 12 must have the id string.string12-edit-menu-item");
        Expect(failures, StringRow.ControlId(12, "delete-menu-item") == "string.string12-delete-menu-item",
            "the Delete item of the row of String 12 must have the id string.string12-delete-menu-item");
    }

    // A String named Test, on the support and the image given, with no nails and no spool.
    private static StringParams RowString(uint id, uint frame, uint image) => new StringParams(id, "Test", frame, null, null, image,
        new StringPlacement(100, new PlacementPoint(0, 0), new PlacementCrop(0, 0, 1, 1)), Array.Empty<uint>(),
        ComputePathParams.Default, string.Empty);

    // The anchored nails follow the image on the rail, because the image is picked first: the rail holds the image, then the
    // anchored nails block, then the image x and y, the reset button and the spools.
    private static void CheckAnchoredBlockAfterImage(List<string> failures)
    {
        var page = new StringPage();
        if (page.FindName("DataPanel") is not Microsoft.UI.Xaml.Controls.StackPanel rail
            || page.FindName("ImageBox") is not Microsoft.UI.Xaml.Controls.ComboBox image
            || page.FindName("AnchoredSetTitle") is not Microsoft.UI.Xaml.Controls.TextBlock title
            || page.FindName("AnchoredSetBox") is not Microsoft.UI.Xaml.Controls.ComboBox set
            || page.FindName("NailProblemText") is not Microsoft.UI.Xaml.Controls.TextBlock problem
            || page.FindName("ImagePositionRow") is not Microsoft.UI.Xaml.Controls.StackPanel position
            || page.FindName("ResetPlacementButton") is not Microsoft.UI.Xaml.Controls.Button reset
            || page.FindName("SpoolPicker") is not Microsoft.UI.Xaml.Controls.ListView spools)
        {
            failures.Add("string page, the rail, the image, the anchored nails block, the image x and y, the reset button and the spools must exist on the page");
            return;
        }
        List<Microsoft.UI.Xaml.UIElement> children = rail.Children.ToList();
        var order = new Microsoft.UI.Xaml.UIElement[] { image, title, set, problem, position, reset, spools };
        int[] indexes = order.Select(child => children.IndexOf(child)).ToArray();
        bool found = indexes.All(index => index >= 0);
        bool inOrder = indexes.Zip(indexes.Skip(1), (before, after) => before < after).All(ok => ok);
        Expect(failures, found && inOrder,
               "the rail must hold the image, the anchored nails title, set and problem text, the image x and y, the reset button and the spools, in this order");
    }

    // A new String keeps the maximum length and the line count the person typed when its support, image or spool changes. A field the
    // person never typed takes the core default, and a field with no core default, or one the person cleared, stays empty.
    private static void CheckTypedLimitsKept(List<string> failures)
    {
        Expect(failures, StringPage.FieldAfterDefaults(5, 10) == 5,
            "a typed maximum length or line count must be kept when the core defaults change");
        Expect(failures, StringPage.FieldAfterDefaults(null, 10) == 10,
            "a maximum length or line count the person never typed must take the core default");
        Expect(failures, double.IsNaN(StringPage.FieldAfterDefaults(null, null)),
            "a field the person never typed with no core default must stay empty");
        Expect(failures, double.IsNaN(StringPage.FieldAfterDefaults(double.NaN, 10)),
            "a field the person cleared must stay empty instead of taking the core default");
    }

    // A start nail is kept for a fixed nail set only: an anchored set has none, and a fixed set keeps the typed one.
    private static void CheckStartNailNeedsFixedSet(List<string> failures)
    {
        var fixedSet = new NailChoice(7, null);
        var anchoredSet = new NailChoice(null, 4);
        Expect(failures, StringNailRules.StartNailOf(fixedSet, 3) == 3, "a fixed nail set must keep the typed start nail");
        Expect(failures, StringNailRules.StartNailOf(fixedSet, null) == null, "an empty start nail must stay empty with a fixed nail set");
        Expect(failures, StringNailRules.StartNailOf(anchoredSet, 3) == null, "an anchored nail set must give no start nail");
        Expect(failures, StringNailRules.StartNailReason(anchoredSet) == StringNailRules.AnchoredStartNailReason,
            "the start nail must be disabled with its reason for an anchored nail set");
        Expect(failures, StringNailRules.StartNailReason(fixedSet) == null, "the start nail must be enabled for a fixed nail set");
    }

    // The fill is not chosen on the String page: its controls and their list are not members of the page (the fill of a String comes
    // from the motif of its anchored set, Images > Anchored nails > Motif pattern).
    private static void CheckFillControlRemoved(List<string> failures)
    {
        const BindingFlags anyMember = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (string name in new[] { "FillPanel", "FillPatternRadios", "FillPatterns", "HatchPanel", "HatchAngleBox", "HatchStepBox",
                                        "PolygonShapeBox", "CellSizeBox", "TriangulationHint", "EulerianHint" })
            Expect(failures, typeof(StringPage).GetField(name, anyMember) == null,
                "the String page must not have the fill control " + name);
    }

    // The sub-tabs of the String editor are Data, Parameters and Run, in this order.
    private static void CheckTabs(List<string> failures)
    {
        StringPage.Tab[] tabs = Enum.GetValues<StringPage.Tab>();
        Expect(failures, tabs.SequenceEqual(new[] { StringPage.Tab.Data, StringPage.Tab.Parameters, StringPage.Tab.Run }),
               "the sub-tabs of the String editor must be Data, Parameters and Run, in this order");
    }

    // A new String takes the first "String <n>" that no String of the project has, so a free number is reused.
    private static void CheckDefaultName(List<string> failures)
    {
        Expect(failures, StringPage.DefaultStringName(Array.Empty<string>()) == "String 1",
            "a new String in an empty project must be named String 1");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 1" }) == "String 2",
            "a new String must skip the name String 1 when it is taken");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 2" }) == "String 1",
            "a new String must reuse the free name String 1");
        Expect(failures, StringPage.DefaultStringName(new[] { "String 1", "String 2", "String 4" }) == "String 3",
            "a new String must take the first free number after the taken ones");
    }

    // Start is refused with the reason of the first missing item, in the order name, support, image, spool, parameters and
    // nail source. A complete String has no reason.
    private static void CheckStartRefusal(List<string> failures)
    {
        var complete = new StringPage.StartState(Name: "Warp", HasSupport: true, HasImage: true, HasSpool: true,
            ParametersRefusal: null, NailSourceRefusal: null);
        Expect(failures, StringPage.StartRefusalOf(complete) == null, "a complete String must not be refused");
        Expect(failures, StringPage.StartRefusalOf(complete with { Name = string.Empty, HasSupport = false, HasImage = false,
            HasSpool = false, ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == NameReason,
            "a String with no name must give the reason of the name first");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasSupport = false, HasImage = false, HasSpool = false,
            ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == SupportReason,
            "a String with no support must give the reason of the support before the image");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasImage = false, HasSpool = false,
            ParametersRefusal = RefusedParameters, NailSourceRefusal = AnchoredNeededReason }) == ImageReason,
            "a String with no image must give the reason of the image before the spool");
        Expect(failures, StringPage.StartRefusalOf(complete with { HasSpool = false, ParametersRefusal = RefusedParameters,
            NailSourceRefusal = AnchoredNeededReason }) == SpoolReason,
            "a String with no spool must give the reason of the spool before the parameters");
        Expect(failures, StringPage.StartRefusalOf(complete with { ParametersRefusal = RefusedParameters,
            NailSourceRefusal = AnchoredNeededReason }) == RefusedParameters,
            "a String with refused parameters must give the refusal verbatim before the nail source");
        Expect(failures, StringPage.StartRefusalOf(complete with { NailSourceRefusal = AnchoredNeededReason }) == AnchoredNeededReason,
            "a String with no nail source must give the reason of the nail source");
    }

    // The text under Start is the reason it is refused, except for a run in progress: the help text of the disabled
    // button gives that reason.
    private static void CheckReadyTextOfRun(List<string> failures)
    {
        Expect(failures, StringPage.ReadyTextOf(StringPage.RunningRefusal) == string.Empty,
            "a run in progress must leave the text under Start empty");
        Expect(failures, StringPage.ReadyTextOf(NameReason) == NameReason,
            "a refusal other than a run in progress must show under Start");
        Expect(failures, StringPage.ReadyTextOf(null) == string.Empty,
            "a String with no refusal must leave the text under Start empty");
    }

    // The run button reads Start when no run is in progress, and Stop while one is (the click sets the run as started before its save
    // is awaited). One button runs and stops: the page has no Stop button.
    private static void CheckRunButton(List<string> failures)
    {
        Expect(failures, StringPage.RunButtonLabel(running: false) == "Start",
            "the run button must read Start when no run is in progress");
        Expect(failures, StringPage.RunButtonLabel(running: true) == "Stop",
            "the run button must read Stop while a run is in progress");
        var page = new StringPage();
        if (page.FindName("StartButton") is not Microsoft.UI.Xaml.Controls.Button start)
        {
            failures.Add("string page, the run button must exist on the page");
            return;
        }
        Expect(failures, (string?)start.Content == "Start"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(start) == "Start",
            "the run button must read Start, with the automation name Start, when the page opens");
        Expect(failures, page.FindName("StopButton") == null,
            "the String page must have no Stop button: the run button stops the run");
    }

    // A completed run is saved as a result. A stopped run, a failed run, a run that is not over, a save in progress and a run
    // already saved are not.
    private static void CheckAutoSaveDecision(List<string> failures)
    {
        uint finished = PathComputationSession.PhaseFinished;
        uint stopped = PathComputationSession.PhaseStopped;
        Expect(failures, StringPage.SavesRun(done: true, phase: finished, failed: false, saving: false, saved: false),
            "a completed run must be saved as a result");
        Expect(failures, !StringPage.SavesRun(done: true, phase: stopped, failed: false, saving: false, saved: false),
            "a stopped run must not be saved");
        Expect(failures, !StringPage.SavesRun(done: true, phase: finished, failed: true, saving: false, saved: false),
            "a failed run must not be saved");
        Expect(failures, !StringPage.SavesRun(done: false, phase: finished, failed: false, saving: false, saved: false),
            "a run that is not over must not be saved");
        Expect(failures, !StringPage.SavesRun(done: true, phase: finished, failed: false, saving: true, saved: false),
            "a save in progress must not be started again");
        Expect(failures, !StringPage.SavesRun(done: true, phase: finished, failed: false, saving: false, saved: true),
            "a completed run that is already saved must not be saved again");
        Expect(failures, new StringPage().FindName("SaveResultButton") == null,
            "the String page must have no Save computation button: a completed run is saved on its own");
    }

    // The discard prompt of a start: an unsaved finished computation asks first. A saved one, a run in progress and no computation
    // do not.
    private static void CheckStartNeedsPrompt(List<string> failures)
    {
        Expect(failures, StringPage.StartNeedsDiscardPrompt(hasJob: true, running: false, saved: false),
            "starting over an unsaved finished computation must ask first");
        Expect(failures, !StringPage.StartNeedsDiscardPrompt(hasJob: true, running: false, saved: true),
            "starting over a saved computation must not ask");
        Expect(failures, !StringPage.StartNeedsDiscardPrompt(hasJob: true, running: true, saved: false),
            "starting while a run goes on must not ask to discard it");
        Expect(failures, !StringPage.StartNeedsDiscardPrompt(hasJob: false, running: false, saved: false),
            "starting with no computation must not ask");
    }

    // The note under the run button says that a stopped run is not saved, and gives the refusal of a save of a finished run. A saved
    // run has no note.
    private static void CheckUnsavedText(List<string> failures)
    {
        Expect(failures, StringPage.UnsavedText(PathComputationSession.PhaseStopped, null) == "The computation is not saved.",
            "a stopped run must say that it is not saved");
        Expect(failures, StringPage.UnsavedText(PathComputationSession.PhaseFinished, "Type a name for the result")
                         == "Type a name for the result.",
            "a finished run that is not saved must give the reason of the refusal, as a sentence");
        Expect(failures, StringPage.UnsavedText(PathComputationSession.PhaseFinished, null) == string.Empty,
            "a finished run that is saved must give no note");
    }

    // The weaving strategy shows with two or more spools. Its choice is stored in the strategy of the String, and a String with one spool
    // is woven sequentially, whatever the choice.
    private static void CheckWeavingStrategy(List<string> failures)
    {
        Expect(failures, !StringPage.WeavingShown(0) && !StringPage.WeavingShown(1),
            "the weaving strategy must not be shown with fewer than two spools");
        Expect(failures, StringPage.WeavingShown(2) && StringPage.WeavingShown(5),
            "the weaving strategy must be shown with two or more spools");
        Expect(failures, StringPage.StrategyOf(1, "interleaved") == "sequential",
            "a String with one spool must be woven sequentially, whatever the choice");
        Expect(failures, StringPage.StrategyOf(2, "interleaved") == "interleaved",
            "a String with two spools and the interleaved choice must store interleaved");
        Expect(failures, StringPage.StrategyOf(2, "sequential") == "sequential",
            "a String with two spools and the sequential choice must store sequential");

        var page = new StringPage();
        if (page.FindName("WeavingRadios") is not Microsoft.UI.Xaml.Controls.RadioButtons group
            || page.FindName("InterleavedRadio") is not Microsoft.UI.Xaml.Controls.RadioButton interleaved)
        {
            failures.Add("string page, the weaving strategy and its interleaved radio button must exist on the page");
            return;
        }
        Expect(failures, group.Visibility == Microsoft.UI.Xaml.Visibility.Collapsed,
            "the weaving strategy must be hidden when no spool is chosen");
        Expect(failures, (string?)group.Header == "Weaving strategy"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(group) == "string.weaving-group",
            "the weaving strategy must have the header Weaving strategy and the id string.weaving-group");
        Expect(failures, Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(interleaved) == "string.interleaved-radio",
            "the interleaved radio button must have the id string.interleaved-radio");

        const BindingFlags instance = BindingFlags.Instance | BindingFlags.NonPublic;
        typeof(StringPage).GetField("_spools", instance)!.SetValue(page, new uint[] { 1, 2 });
        group.SelectedIndex = 1;
        var stored = (ComputePathParams)typeof(StringPage).GetMethod("PageParameters", instance)!.Invoke(page, null)!;
        Expect(failures, stored.Strategy == "interleaved",
            "the interleaved choice of a String with two spools must be stored as its strategy");
        typeof(StringPage).GetField("_spools", instance)!.SetValue(page, new uint[] { 1 });
        stored = (ComputePathParams)typeof(StringPage).GetMethod("PageParameters", instance)!.Invoke(page, null)!;
        Expect(failures, stored.Strategy == "sequential",
            "a String with one spool must store the sequential strategy, whatever the choice");
    }

    // Add String and the run button have their own handlers, so they are tagged window: the prototype's notice (Notice.WireAll) leaves
    // the tagged buttons alone and does not show "Not connected in this prototype" on them.
    private static void CheckOwnHandlerButtonsNoNotice(List<string> failures)
    {
        var page = new StringPage();
        foreach (string name in new[] { "AddButton", "StartButton" })
            Expect(failures, page.FindName(name) is Microsoft.UI.Xaml.Controls.Button { Tag: "window" },
                name + " must be tagged window, so the prototype notice is not shown on it");
    }

    // The run has no progress bar and no residual gauge. Its progress texts stay, and the layer slider sits directly under the reason
    // of the run (the line limit reached label), which ends the progress panel.
    private static void CheckRunPanelLayout(List<string> failures)
    {
        var page = new StringPage();
        foreach (string name in new[] { "ComputeProgress", "ResidualGauge", "ResidualText" })
            Expect(failures, page.FindName(name) == null, "the String page must have no " + name + ": the run has no progress bar");
        if (page.FindName("RunStatusText") is not Microsoft.UI.Xaml.Controls.TextBlock note
            || page.FindName("ProgressPanel") is not Microsoft.UI.Xaml.Controls.StackPanel progress
            || page.FindName("ProgressReasonText") is not Microsoft.UI.Xaml.Controls.TextBlock reason
            || page.FindName("LayerSlider") is not Microsoft.UI.Xaml.Controls.Slider layer
            || page.FindName("RunPanel") is not Microsoft.UI.Xaml.Controls.StackPanel run)
        {
            failures.Add("string page, the run status, the progress panel, the layer slider and the run panel must exist on the page");
            return;
        }
        string[] ids = { "string.run-status-text", "string.progress-panel", "string.progress-phase", "string.progress-lines",
                         "string.progress-length", "string.progress-error", "string.progress-reason", "string.progress-level" };
        string[] found = { AutomationIdOf(note), AutomationIdOf(progress), AutomationIdOf(reason),
                           AutomationIdOf(page.FindName("ProgressPhaseText")), AutomationIdOf(page.FindName("ProgressLinesText")),
                           AutomationIdOf(page.FindName("ProgressLengthText")), AutomationIdOf(page.FindName("ProgressErrorText")),
                           AutomationIdOf(page.FindName("ProgressLevelText")) };
        Expect(failures, found.SequenceEqual(ids), "the run must keep its status and progress texts, with their ids");
        Expect(failures, progress.Children.Last() == reason,
            "the reason of the run must end the progress panel, so the layer slider can sit under it");
        List<Microsoft.UI.Xaml.UIElement> children = run.Children.ToList();
        Expect(failures, children.IndexOf(layer) >= 0 && children.IndexOf(layer) == children.IndexOf(progress) + 1,
            "the layer slider must sit directly under the progress panel, which ends with the reason");
    }

    // The anchored sets of an image: each set of the image, in the order of the project. A set of another image is not listed.
    private static void CheckAnchoredSetsOfImage(List<string> failures)
    {
        var sets = new[] { new AnchoredSet(3, "Edge", 7), new AnchoredSet(4, "Motif", 7), new AnchoredSet(5, "Edge", 9) };
        Expect(failures, StringPage.SetsOfImage(sets, 7).Select(set => set.Id).SequenceEqual(new uint[] { 3, 4 }),
            "a String of an image with two anchored sets must list both, in the order of the project");
        Expect(failures, StringPage.SetsOfImage(sets, 9).Select(set => set.Id).SequenceEqual(new uint[] { 5 }),
            "a String must not list the anchored set of another image");
        Expect(failures, StringPage.SetsOfImage(sets, 1).Count == 0, "an image with no anchored set must list none");
    }

    // A set chosen on one side gives No nails on the other side, so a String takes one nail source.
    private static void CheckChoiceForcesOtherNoNails(List<string> failures)
    {
        var facts = Facts(new uint[] { 3 }, new uint[] { 4 });
        Expect(failures, StringNailRules.AfterFixedSet(3) == new NailChoice(3, null),
            "choosing a fixed nail set must give No nails on the anchored side");
        Expect(failures, StringNailRules.AfterAnchoredSet(4) == new NailChoice(null, 4),
            "choosing an anchored set must give No nails on the fixed side");
        Expect(failures, !StringNailRules.FixedShowsNoNails(facts, new NailChoice(3, null)),
            "the fixed side must not show No nails while a fixed nail set is chosen");
        Expect(failures, StringNailRules.AnchoredShowsNoNails(facts, new NailChoice(3, null)),
            "the anchored side must show No nails while a fixed nail set is chosen");
        Expect(failures, StringNailRules.FixedShowsNoNails(facts, new NailChoice(null, 4)),
            "the fixed side must show No nails while an anchored set is chosen");
        Expect(failures, !StringNailRules.AnchoredShowsNoNails(facts, new NailChoice(null, 4)),
            "the anchored side must not show No nails while an anchored set is chosen");
    }

    // No nails on one side keeps the only set of the other side. Several sets leave the other side empty for the user to pick.
    private static void CheckNoNailsKeepsOtherSet(List<string> failures)
    {
        var oneEach = Facts(new uint[] { 3 }, new uint[] { 4 });
        var severalAnchored = Facts(new uint[] { 3 }, new uint[] { 4, 5 });
        var severalFixed = Facts(new uint[] { 3, 9 }, new uint[] { 4 });
        Expect(failures, StringNailRules.AfterFixedNoNails(oneEach) == new NailChoice(null, 4),
            "No nails on the fixed side must keep the only anchored set of the image");
        Expect(failures, StringNailRules.AfterFixedNoNails(severalAnchored) == new NailChoice(null, null),
            "No nails on the fixed side must leave the anchored choice empty when the image has several sets");
        Expect(failures, StringNailRules.AfterAnchoredNoNails(oneEach) == new NailChoice(3, null),
            "No nails on the anchored side must keep the only fixed set of the support");
        Expect(failures, StringNailRules.AfterAnchoredNoNails(severalFixed) == new NailChoice(null, null),
            "No nails on the anchored side must leave the fixed choice empty when the support has several sets");
    }

    // A support change selects the only fixed set of the new support, and keeps the anchored set of the image.
    private static void CheckSupportChangeSelectsItsSet(List<string> failures)
    {
        var onlyFixed = Facts(new uint[] { 7 }, Array.Empty<uint>());
        var severalFixed = Facts(new uint[] { 7, 9 }, new uint[] { 4 });
        var noFixed = Facts(Array.Empty<uint>(), new uint[] { 4 });
        var noSets = Facts(Array.Empty<uint>(), Array.Empty<uint>());
        Expect(failures, StringNailRules.AfterSupportChange(onlyFixed, new NailChoice(null, null)) == new NailChoice(7, null),
            "a support change must select the only fixed set of the new support");
        Expect(failures, StringNailRules.AfterSupportChange(severalFixed, new NailChoice(null, 4)) == new NailChoice(null, 4),
            "a support change must keep the anchored set of the image");
        Expect(failures, StringNailRules.AfterSupportChange(noSets, new NailChoice(7, null)) == new NailChoice(null, null),
            "a support change must drop the fixed set of the old support");
        Expect(failures, StringNailRules.AfterSupportChange(noFixed, new NailChoice(null, null)) == new NailChoice(null, 4),
            "a support change with no fixed set must select the only anchored set of the image");
    }

    // An image change selects the only anchored set of the new image. An image with no anchored set leaves the fixed set of
    // the support to the user when the support has several sets.
    private static void CheckImageChangeSelectsItsSet(List<string> failures)
    {
        var oneAnchored = Facts(new uint[] { 7 }, new uint[] { 4 });
        var severalAnchored = Facts(new uint[] { 7 }, new uint[] { 4, 5 });
        var noAnchored = Facts(new uint[] { 7 }, Array.Empty<uint>());
        var severalFixed = Facts(new uint[] { 7, 9 }, Array.Empty<uint>());
        Expect(failures, StringNailRules.AfterImageChange(oneAnchored, new NailChoice(7, null)) == new NailChoice(null, 4),
            "an image change must select the only anchored set of the new image");
        Expect(failures, StringNailRules.AfterImageChange(severalAnchored, new NailChoice(7, null)) == new NailChoice(7, null),
            "an image with several anchored sets must keep the fixed set chosen");
        Expect(failures, StringNailRules.AfterImageChange(noAnchored, new NailChoice(null, null)) == new NailChoice(7, null),
            "an image with no anchored set must select the only fixed set of the support");
        Expect(failures, StringNailRules.AfterImageChange(severalFixed, new NailChoice(null, null)) == new NailChoice(null, null),
            "an image with no anchored set must leave the fixed choice empty when the support has several sets");
    }

    // A String with No nails on both sides is refused. The reason names the side that must take a set.
    private static void CheckBothNoNailsRefused(List<string> failures)
    {
        var noSets = Facts(Array.Empty<uint>(), Array.Empty<uint>());
        var fixedOnly = Facts(new uint[] { 3 }, Array.Empty<uint>());
        var anchoredOnly = Facts(Array.Empty<uint>(), new uint[] { 4 });
        var both = Facts(new uint[] { 3 }, new uint[] { 4 });
        var noneChosen = new NailChoice(null, null);
        Expect(failures, StringNailRules.RefusalOf(noSets, noneChosen) == StringNailRules.NoNailSourceReason,
            "a String with no fixed and no anchored nail set must be refused with the reason of the nail source");
        Expect(failures, StringNailRules.RefusalOf(fixedOnly, noneChosen) == StringNailRules.FixedNeededReason,
            "a String whose only source is a fixed nail set must be refused until that set is chosen");
        Expect(failures, StringNailRules.RefusalOf(anchoredOnly, noneChosen) == StringNailRules.AnchoredNeededReason,
            "a String whose only source is an anchored set must be refused until that set is chosen");
        Expect(failures, StringNailRules.RefusalOf(both, noneChosen) == StringNailRules.FixedOrAnchoredNeededReason,
            "a String with both kinds of sets available must be refused until one of them is chosen");
        Expect(failures, StringNailRules.RefusalOf(both, new NailChoice(3, null)) == null,
            "a chosen fixed nail set must be a valid nail source when the image has anchored sets");
        Expect(failures, StringNailRules.RefusalOf(both, new NailChoice(null, 4)) == null,
            "a chosen anchored set must be a valid nail source when the support has fixed nails");
        Expect(failures, StringNailRules.RefusalOf(fixedOnly, new NailChoice(3, null)) == null,
            "a chosen fixed nail set must be a valid nail source when the image has no anchored set");
        Expect(failures, StringNailRules.RefusalOf(both, new NailChoice(3, 4)) == StringNailRules.BothNailSourcesReason,
            "a String with a fixed nail set and an anchored set must be refused with the reason of both sources");
    }

    // A support change followed by an image change leaves the anchored set of the image as the one nail source.
    private static void CheckSupportAndImageTakeOneSource(List<string> failures)
    {
        var facts = Facts(new uint[] { 7 }, new uint[] { 4 });
        var choice = StringNailRules.AfterImageChange(facts, StringNailRules.AfterSupportChange(facts, new NailChoice(null, null)));
        Expect(failures, choice == new NailChoice(null, 4) && StringNailRules.RefusalOf(facts, choice) == null,
            "a support with fixed nails and an image with anchored nails can both be chosen, and the String takes one of them");
    }

    // An image with no anchored set has no anchored choice, so its dropdown is disabled and shows No nails.
    private static void CheckAnchoredBoxWhenNoSet(List<string> failures)
    {
        var fixedOnly = Facts(new uint[] { 3 }, Array.Empty<uint>());
        var noSets = Facts(Array.Empty<uint>(), Array.Empty<uint>());
        Expect(failures, !StringNailRules.AnchoredBoxEnabled(fixedOnly),
            "the anchored set dropdown must be disabled when the image has no anchored set");
        Expect(failures, StringNailRules.AnchoredShowsNoNails(fixedOnly, new NailChoice(3, null)),
            "the anchored set dropdown must show No nails when the image has no anchored set and a fixed set is chosen");
        Expect(failures, StringNailRules.AnchoredShowsNoNails(noSets, new NailChoice(null, null)),
            "the anchored set dropdown must show No nails when neither side has a set");
        Expect(failures, StringNailRules.AnchoredBoxEnabled(Facts(new uint[] { 3 }, new uint[] { 4 })),
            "the anchored set dropdown must be enabled when the image has anchored sets");
        Expect(failures, !StringNailRules.FixedNoNailsEnabled(fixedOnly),
            "the No nails entry of the fixed side must be disabled when the image has no anchored set");
        Expect(failures, !StringNailRules.AnchoredNoNailsEnabled(Facts(Array.Empty<uint>(), new uint[] { 4 })),
            "the No nails entry of the anchored side must be disabled when the support has no fixed set");
    }

    // A solid shape image takes an anchored set. The fixed side stays on No nails and cannot change, and the anchored side
    // has no No nails entry.
    private static void CheckSolidImageTakesAnchoredSet(List<string> failures)
    {
        var solid = Facts(new uint[] { 7 }, new uint[] { 4 }, solid: true);
        Expect(failures, !StringNailRules.FixedBoxEnabled(solid),
            "a solid shape image must disable the fixed nail set dropdown");
        Expect(failures, !StringNailRules.FixedNoNailsEnabled(solid),
            "a solid shape image must not offer No nails on the fixed side");
        Expect(failures, !StringNailRules.AnchoredNoNailsEnabled(solid),
            "a solid shape image must not offer No nails on the anchored side");
        Expect(failures, StringNailRules.FixedShowsNoNails(solid, new NailChoice(null, 4)),
            "a solid shape image with an anchored set must show No nails on the fixed side");
        Expect(failures, StringNailRules.AfterImageChange(solid, new NailChoice(7, null)) == new NailChoice(null, 4),
            "a solid shape image must take its only anchored set on an image change");
        Expect(failures, StringNailRules.RefusalOf(solid, new NailChoice(null, 4)) == null,
            "a solid shape image with an anchored set must not be refused");
    }

    // A solid shape image needs an anchored set, so a fixed set alone is refused.
    private static void CheckSolidImageWithoutAnchoredSetRefused(List<string> failures)
    {
        var solidNoAnchored = Facts(new uint[] { 7 }, Array.Empty<uint>(), solid: true);
        var solidSeveralAnchored = Facts(new uint[] { 7 }, new uint[] { 4, 5 }, solid: true);
        var solidOneAnchored = Facts(new uint[] { 7 }, new uint[] { 4 }, solid: true);
        Expect(failures, StringNailRules.RefusalOf(solidNoAnchored, new NailChoice(7, null)) == StringNailRules.SolidNoAnchoredReason,
            "a solid shape image with no anchored set must be refused even when a fixed nail set is chosen");
        Expect(failures, StringNailRules.RefusalOf(solidNoAnchored, new NailChoice(null, null)) == StringNailRules.SolidNoAnchoredReason,
            "a solid shape image with no anchored set must be refused when no set is chosen");
        Expect(failures, StringNailRules.RefusalOf(solidSeveralAnchored, new NailChoice(null, null)) == StringNailRules.AnchoredNeededReason,
            "a solid shape image with several anchored sets must be refused until one of them is chosen");
        Expect(failures, StringNailRules.RefusalOf(solidOneAnchored, new NailChoice(7, null)) == StringNailRules.AnchoredNeededReason,
            "a solid shape image with an anchored set available must be refused when a fixed nail set is chosen");
    }

    // The disabled No nails entry of the anchored dropdown gives its reason: the solid shape reason for a solid image, the
    // no fixed set reason for a support with no fixed set. An enabled entry has no reason.
    private static void CheckAnchoredNoNailsReason(List<string> failures)
    {
        var solid = Facts(new uint[] { 7 }, new uint[] { 4 }, solid: true);
        var noFixed = Facts(Array.Empty<uint>(), new uint[] { 4 });
        var fixedSet = Facts(new uint[] { 3 }, new uint[] { 4 });
        Expect(failures, StringNailRules.AnchoredNoNailsReason(solid) == StringNailRules.SolidFixedReason,
            "the No nails entry of a solid shape image must give the solid shape reason");
        Expect(failures, StringNailRules.AnchoredNoNailsReason(noFixed) == StringNailRules.NoFixedSetReason,
            "the No nails entry of a support with no fixed set must give the no fixed set reason");
        Expect(failures, StringNailRules.AnchoredNoNailsReason(fixedSet) == null,
            "an enabled No nails entry of the anchored dropdown must give no reason");
    }

    // A new String starts with the support or the image of the project when the project has exactly one of them.
    private static void CheckSoleSupportAndImage(List<string> failures)
    {
        var circle = new SupportItem(5, "Circle", false, new ShapeSpec("Circle", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", string.Empty, Array.Empty<double>());
        var square = new SupportItem(6, "Square", false, new ShapeSpec("Square", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", string.Empty, Array.Empty<double>());
        Expect(failures, StringPage.SoleSupportId(new[] { circle }) == 5,
            "a new String must start with the support of a project that has one support");
        Expect(failures, StringPage.SoleSupportId(Array.Empty<SupportItem>()) == null,
            "a new String must start with no support when the project has none");
        Expect(failures, StringPage.SoleSupportId(new[] { circle, square }) == null,
            "a new String must start with no support when the project has two");
        var photo = new ImageItem(7, "Photo", "PNG");
        var scan = new ImageItem(9, "Scan", "PNG");
        Expect(failures, StringPage.SoleImageId(new[] { photo }) == 7,
            "a new String must start with the image of a project that has one image");
        Expect(failures, StringPage.SoleImageId(Array.Empty<ImageItem>()) == null,
            "a new String must start with no image when the project has none");
        Expect(failures, StringPage.SoleImageId(new[] { photo, scan }) == null,
            "a new String must start with no image when the project has two images");
    }

    // The anchored count reads "Nails placed: <n> of <max>", with the numbers as they are (no digit grouping).
    private static void CheckAnchoredCountText(List<string> failures)
    {
        Expect(failures, StringPage.AnchoredCountText(3, 10) == "Nails placed: 3 of 10",
            "the anchored count must read Nails placed: 3 of 10");
        Expect(failures, StringPage.AnchoredCountText(0, 500) == "Nails placed: 0 of 500",
            "a count of 0 must read Nails placed: 0 of 500");
        Expect(failures, StringPage.AnchoredCountText(100000, 100000) == "Nails placed: 100000 of 100000",
            "the anchored count must not group the digits of a large count");
    }

    // The tip of a heart (the point lowest on the support picker) is drawn below the center on the picker, in a layout thumbnail
    // and on the String stage. The core is y up, so the tip has the least y. The stage draws y as center - y * scale, so the
    // stage outline is the core outline, and the thumbnail draws the tip where the stage does.
    private static void CheckStageOrientation(List<string> failures)
    {
        double[] heart = SupportStore.Resolve(new ShapeSpec("Heart", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int tip = 0;
        for (int i = 0; i + 1 < heart.Length; i += 2)
        {
            if (heart[i + 1] < heart[2 * tip + 1])
                tip = i / 2;
        }
        double lowest = heart[2 * tip + 1];
        Expect(failures, lowest < 0, "the tip of the heart must lie below the center in the core (y up)");
        Expect(failures, Near(LayoutDrawing.PolylinePoints(heart, 1, 0)[tip].Y, -lowest),
               "a layout thumbnail must draw the heart tip where the stage does");
        SupportOutlineMm stage = StringStage.StagePointsOf(heart);
        Expect(failures, Near(stage.Points[tip].Y, lowest), "the String stage outline must be the core outline");
        Expect(failures, Near(0 - stage.Points[tip].Y, -lowest), "the String stage must draw the heart tip below the center");
    }

    // The image pan is stored with y up, as the mm position of the image is: a pan down on the stage (positive pixels) is a
    // negative y in the placement, and the way back gives the same pan.
    private static void CheckPanUp(List<string> failures)
    {
        var geometry = new StringGeometry(0, false, false, 100, 0, 0.1, 0.5, 0.5, 1, 1);
        StringPlacement placement = StringStage.PlacementOf(geometry, (100, 100), (100, 100));
        Expect(failures, Near(placement.Pan.Y, -0.1), "a pan down on the String stage must be stored with a negative y");
        StringGeometry back = StringStage.ToStage(new ImageGeometry(0, false, false), placement, (100, 100), (100, 100));
        Expect(failures, Near(back.PanY, 0.1), "the stored pan must come back to the String stage unchanged");
    }

    private static NailFacts Facts(uint[] fixedSets, uint[] anchoredSets, bool solid = false) => new NailFacts(fixedSets, anchoredSets, solid);

    // The automation id of a page element, empty when the element is missing.
    private static string AutomationIdOf(object? element) =>
        element is Microsoft.UI.Xaml.DependencyObject item ? Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(item) : string.Empty;

    // The notice of a lower resolution shows when the run uses a higher level than the one chosen: level 0 is the standard
    // resolution, and each higher level is lower. A chosen index outside the list counts as the nearest entry.
    private static void CheckLowerResolutionUsed(List<string> failures)
    {
        Expect(failures, !StringPage.LowerResolutionUsed(0, 0),
            "a run at the standard resolution with the standard choice must give no notice");
        Expect(failures, StringPage.LowerResolutionUsed(2, 0),
            "a run at the low memory level with the standard choice must give the notice");
        Expect(failures, !StringPage.LowerResolutionUsed(1, 1),
            "a run at the chosen level must give no notice");
        Expect(failures, !StringPage.LowerResolutionUsed(0, 2),
            "a run at a higher resolution than the one chosen must give no notice");
        Expect(failures, StringPage.LowerResolutionUsed(1, -1),
            "no choice counts as the standard resolution, so a run at a lower level must give the notice");
        Expect(failures, !StringPage.LowerResolutionUsed(2, 5),
            "a choice past the list counts as its last entry, so a run at that entry must give no notice");
    }

    private static bool Near(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("string page, " + what);
    }
}
