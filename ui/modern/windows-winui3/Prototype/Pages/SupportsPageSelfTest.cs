// The checks of the Supports editor that need no UI: the width of the options column is the one of App.xaml
// (SupportOptionsWidth), two fields of a pair share a row from that width and not below it, and the outline of a support
// is the accent colour where it reads on the fill, else black or white (SupportStore.OutlineColour), and it is drawn 2 px wide
// (DrawingStyle.SupportThickness). The preview of a support fits its outline in the 96 px preview box
// (SupportsPage.PreviewPoints). The Shape and Fixed nails sub-tabs, the ranges and the reasons of the fixed nail sets, the
// shapes and the default specs of a nailing area, and the stage orientation are checked here too.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Animation;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

internal static class SupportsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckOptionsWidth(failures);
        CheckPreview(failures);
        CheckOutlineColour(failures);
        CheckOutlineThickness(failures);
        CheckExplodedViewsShipped(failures);
        CheckIntroBlink(failures);
        CheckSubTabs(failures);
        CheckFixedFills(failures);
        CheckNailCount(failures);
        CheckGenerateReason(failures);
        CheckStoredSetReadOnly(failures);
        CheckNailingAreaKeys(failures);
        CheckShapeBoxes(failures);
        CheckDefaultSpecs(failures);
        CheckFillIcons(failures);
        CheckIconNails(failures);
        CheckDefaultSetName(failures);
        CheckFit(failures);
        CheckStageOrientation(failures);
    }

    // The sub-tabs of the support editor are Shape, then Fixed nails. The SelectorBar items of the XAML follow this order.
    private static void CheckSubTabs(List<string> failures)
    {
        Expect(failures, Enum.GetValues<SupportTab>().SequenceEqual(new[] { SupportTab.Shape, SupportTab.FixedNails }),
            "the sub-tabs of the support editor must be Shape, then Fixed nails");
    }

    // The Fill dropdown of Fixed nails lists Outline and Grid only, in that order.
    private static void CheckFixedFills(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedFills.SequenceEqual(new[] { "outline", "grid" }),
            "the Fill list of Fixed nails must be Outline and Grid only");
    }

    // The number of nails of a fixed nail set is 5 to 100,000, and 500 by default.
    private static void CheckNailCount(List<string> failures)
    {
        Expect(failures, SupportsPage.NailCountMin == 5 && SupportsPage.NailCountMax == 100000 && SupportsPage.NailCountDefault == 500,
            "the number of nails must range from 5 to 100,000, with 500 by default");
        Expect(failures, SupportsPage.NailCountRange == "5 to 100,000, default 500",
            "the number of nails must be described as 5 to 100,000, default 500");
    }

    // Generate is off, with the reason, when a String uses the support with an image that has anchored nails. The reason names
    // those Strings. A support that no String blocks, or one with an empty list, gives no reason.
    private static void CheckGenerateReason(List<string> failures)
    {
        var sources = new NailSources(
            new Dictionary<uint, FrameSource>
            {
                [7] = new FrameSource(false, new[] { (3u, "Logo") }),
                [8] = new FrameSource(false, Array.Empty<(uint Id, string Name)>()),
            },
            new Dictionary<uint, ImageSource>());
        string? blocked = SupportsPage.GenerateBlockReason(sources, 7);
        Expect(failures, blocked != null && blocked.Contains("Logo") && blocked.Contains("String"),
            "Generate must be off with a reason that names the Strings blocking the support");
        Expect(failures, SupportsPage.GenerateBlockReason(sources, 8) == null,
            "Generate must not be off for a support that no String blocks");
        Expect(failures, SupportsPage.GenerateBlockReason(sources, 9) == null,
            "Generate must not be off for a support the project does not list");
    }

    // A stored fixed nail set is read only: its values are not editable, also in a light project, and its note names the Strings
    // that use it. A new set is editable in a project that is not light.
    private static void CheckStoredSetReadOnly(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedSetIsEditable(null, lightProject: false), "a new fixed nail set must be editable");
        Expect(failures, !SupportsPage.FixedSetIsEditable(5, lightProject: false), "a stored fixed nail set must be read only");
        Expect(failures, !SupportsPage.FixedSetIsEditable(null, lightProject: true),
            "a fixed nail set of a light project must be read only");
        string note = SupportsPage.StoredSetNote(new FixedSetSummary(5, "Ring", 2, 0, 0, new[] { "Logo" }));
        Expect(failures, note.Contains("read only") && note.Contains("Logo"),
            "the note of a stored fixed nail set must say it is read only and name the Strings that use it");
    }

    // The Nailing area dropdown of Fixed nails lists the eleven shapes of the support picker, in its order, CSV coordinates last.
    private static void CheckNailingAreaKeys(List<string> failures)
    {
        Expect(failures, SupportsPage.NailingAreaKeys.Count == 11, "the Nailing area dropdown must list the eleven shapes");
        Expect(failures, SupportsPage.NailingAreaKeys[0] == "circle", "the first shape of the Nailing area dropdown must be the circle");
        Expect(failures, SupportsPage.NailingAreaKeys[^1] == "free",
            "CSV coordinates must be the last shape of the Nailing area dropdown, where it is disabled");
    }

    // A shape thumbnail takes the nailing area defaults: 200 by 150 mm, and a 200 mm square for the circle and the square.
    private static void CheckShapeBoxes(List<string> failures)
    {
        Expect(failures, SupportsPage.ShapeBoxOf("circle") == (200, 200), "a circle must be drawn in a 200 mm square");
        Expect(failures, SupportsPage.ShapeBoxOf("square") == (200, 200), "a square must be drawn in a 200 mm square");
        Expect(failures, SupportsPage.ShapeBoxOf("rectangle") == (200, 150), "a rectangle must be drawn in 200 by 150 mm");
        Expect(failures, SupportsPage.ShapeBoxOf("ellipse") == (200, 150), "an ellipse must be drawn in 200 by 150 mm");
    }

    // A new fixed nail set starts on the box of its shape and on the default details of the support picker, as a new support does.
    private static void CheckDefaultSpecs(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultSpecOf("circle") == new ShapeSpec("Circle", 200, 200, new ShapeDetails()),
            "a new circle fixed nail set must start with a 200 mm diameter and the default details");
        Expect(failures, SupportsPage.DefaultSpecOf("drop") == new ShapeSpec("Drop", 200, 150, new ShapeDetails()),
            "a new drop fixed nail set must start in a 200 by 150 mm box with the default exponent m");
        Expect(failures, SupportsPage.DefaultSpecOf("clover") == new ShapeSpec("Clover", 200, 150, new ShapeDetails()),
            "a new clover fixed nail set must start with the default number of petals");
    }

    // The icon of each Fixed nails fill, in the order of PlacementIcons: Outline 0, Grid 3.
    private static void CheckFillIcons(List<string> failures)
    {
        Expect(failures, SupportsPage.IconIndexOf("outline") == 0, "the Outline fill must use icon 0");
        Expect(failures, SupportsPage.IconIndexOf("grid") == 3, "the Grid fill must use icon 3");
    }

    // The icons of the Fixed nails fills draw nails.
    private static void CheckIconNails(List<string> failures)
    {
        foreach (string fill in SupportsPage.FixedFills)
            Expect(failures, PlacementIcons.NailPoints(SupportsPage.IconIndexOf(fill)).Count > 0,
                "the icon of the " + fill + " fill must draw nails");
    }

    // The name of a new fixed nail set is the first "Fixed nail set <n>" that no set of the project has.
    private static void CheckDefaultSetName(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultSetName(Array.Empty<string>()) == "Fixed nail set 1",
            "a new fixed nail set in a project with none must be named Fixed nail set 1");
        Expect(failures, SupportsPage.DefaultSetName(new[] { "Fixed nail set 1", "Fixed nail set 2" }) == "Fixed nail set 3",
            "a new fixed nail set must take the first free number after the taken ones");
        Expect(failures, SupportsPage.DefaultSetName(new[] { "Fixed nail set 2" }) == "Fixed nail set 1",
            "a new fixed nail set must reuse the free name Fixed nail set 1");
    }

    // A 200 by 150 mm outline in a 40 px square with a 2 px margin: 36 by 27 px (the proportions kept), centred on both axes.
    private static void CheckFit(List<string> failures)
    {
        var rectangle = new (double X, double Y)[] { (-100, -75), (100, -75), (100, 75), (-100, 75) };
        List<Point> fitted = ShapeThumbnails.FitPoints(rectangle, 40, 2);
        Expect(failures, fitted.Count == 4, "the fit must keep every point of the outline");
        Expect(failures, NearExact(fitted[0].X, 2) && NearExact(fitted[0].Y, 6.5), "the fit must place the top left corner at (2, 6.5)");
        Expect(failures, NearExact(fitted[2].X, 38) && NearExact(fitted[2].Y, 33.5), "the fit must place the bottom right corner at (38, 33.5)");
        Expect(failures, NearExact(fitted[2].X - fitted[0].X, 36) && NearExact(fitted[2].Y - fitted[0].Y, 27),
               "the fit must draw a 200 by 150 outline as 36 by 27 px");
    }

    private static bool NearExact(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    // The tip of a heart (the point lowest on the support picker) is drawn below the centre in the core (y down). The stage takes
    // y up, as the nails are, so the stage outline is the core outline with y negated.
    private static void CheckStageOrientation(List<string> failures)
    {
        double[] heart = SupportStore.Resolve(new ShapeSpec("Heart", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int tip = 0;
        for (int i = 0; i + 1 < heart.Length; i += 2)
        {
            if (heart[i + 1] > heart[2 * tip + 1])
                tip = i / 2;
        }
        double lowest = heart[2 * tip + 1];
        Expect(failures, lowest > 0, "the tip of the heart must lie below the centre in the core (y down)");
        SupportOutlineMm stage = SupportsPage.StagePointsOf(heart);
        Expect(failures, Near(stage.Points[tip].Y, -lowest), "the Fixed nails stage outline must be the core outline with y negated");
        Expect(failures, Near(0 - stage.Points[tip].Y, lowest), "the Fixed nails stage must draw the heart tip where the picker does");
    }

    // The exploded views (ExplodedView) are shown from Assets, next to the executable. The build copies them from ui/assets/exploded-view.
    private static void CheckExplodedViewsShipped(List<string> failures)
    {
        string[] fileNames = { ExplodedView.SupportFile, ExplodedView.ImageFile, ExplodedView.NailsFile, ExplodedView.StringsFile, ExplodedView.SpoolFile, ExplodedView.PlainFile };
        foreach (string fileName in fileNames)
        {
            Expect(failures, File.Exists(ExplodedView.FilePath(fileName)),
                "the exploded view is not next to the executable (Assets/" + fileName + ")");
        }
    }

    // The intro images blink when their tab opens (ExplodedView.PlanBlink): the highlighted picture and the plain one take
    // turns, BlinkCount times, and nothing blinks when the system animations are off.
    private static void CheckIntroBlink(List<string> failures)
    {
        var highlighted = new Image();
        var plain = new Image();
        Expect(failures, ExplodedView.PlanBlink(highlighted, plain, animationsEnabled: false) == null,
            "the intro image must not blink when the system animations are off");
        Storyboard? blink = ExplodedView.PlanBlink(highlighted, plain, animationsEnabled: true);
        if (blink == null)
        {
            Expect(failures, false, "the intro image must blink when the system animations are on");
            return;
        }
        Expect(failures, blink.Children.Count == 2, "a blink must hold two animations, one per picture");
        if (blink.Children.Count != 2 || blink.Children[0] is not DoubleAnimationUsingKeyFrames highlightedOpacity
            || blink.Children[1] is not DoubleAnimationUsingKeyFrames plainOpacity)
            return;
        CheckBlinkAnimation(failures, highlightedOpacity, new double[] { 1, 0, 1 }, "the highlighted picture");
        CheckBlinkAnimation(failures, plainOpacity, new double[] { 0, 1, 0 }, "the plain picture");
    }

    // One animation of a blink: the Opacity of a picture, repeated BlinkCount times over BlinkPeriod, with its values at 0, 0.25 s
    // and 0.5 s.
    private static void CheckBlinkAnimation(List<string> failures, DoubleAnimationUsingKeyFrames animation, double[] values, string picture)
    {
        Expect(failures, Storyboard.GetTargetProperty(animation) == "Opacity", "the blink must animate the Opacity of " + picture);
        Expect(failures, animation.RepeatBehavior.Type == RepeatBehaviorType.Count && animation.RepeatBehavior.Count == 3,
            "the blink must repeat 3 times");
        Expect(failures, animation.Duration.TimeSpan == TimeSpan.FromMilliseconds(500), "a blink must last 0.5 s");
        Expect(failures, HasKeyValues(animation, values), "the blink of " + picture + " must take the values " + string.Join(", ", values));
        TimeSpan[] times = animation.KeyFrames.Select(frame => frame.KeyTime.TimeSpan).ToArray();
        Expect(failures, times.SequenceEqual(new[] { TimeSpan.Zero, TimeSpan.FromMilliseconds(250), TimeSpan.FromMilliseconds(500) }),
            "the key frames of a blink must be at 0, 0.25 s and 0.5 s");
    }

    private static bool HasKeyValues(DoubleAnimationUsingKeyFrames animation, double[] expected) =>
        animation.KeyFrames.Select(frame => frame.Value).SequenceEqual(expected);

    // The one support outline (DrawingStyle) is 2 px wide. The drawings of a support take that constant: NailImage and JobStage
    // read it in their code. A check without UI cannot read the stroke of a control, so it checks the constant itself.
    private static void CheckOutlineThickness(List<string> failures)
    {
        Expect(failures, DrawingStyle.SupportThickness == 2, "the support outline must be 2 px thick (DrawingStyle.SupportThickness)");
    }

    // The accent is passed in, so the checks hold whatever the theme accent of the user is. On white the accent reads and is the
    // outline. On pure blue the accent does not read (contrast under 3:1), so the outline is white, the colour that contrasts most.
    private static void CheckOutlineColour(List<string> failures)
    {
        Windows.UI.Color accent = Windows.UI.Color.FromArgb(255, 0x00, 0x78, 0xD4);
        Expect(failures, SameRgb(SupportStore.OutlineColour(Microsoft.UI.Colors.White, accent), accent),
            "the outline of a support on white must be the accent colour");
        Expect(failures, SameRgb(SupportStore.OutlineColour(Windows.UI.Color.FromArgb(255, 0x00, 0x00, 0xFF), accent), Microsoft.UI.Colors.White),
            "the outline of a support on pure blue must be white, as the accent does not read on it");
    }

    private static bool SameRgb(Windows.UI.Color colour, Windows.UI.Color expected) =>
        colour.R == expected.R && colour.G == expected.G && colour.B == expected.B;

    // One width is both the breakpoint of the two-field rows and the widest the column grows to, so the rows share a field pair
    // exactly when the column is at its widest.
    private static void CheckOptionsWidth(List<string> failures)
    {
        Expect(failures, SupportsPage.OptionsWidth == 440, "the options column is 440 px wide at most (App.xaml SupportOptionsWidth)");
        Expect(failures, SupportsPage.SideBySideAt(440), "two fields share a row at 440 px");
        Expect(failures, !SupportsPage.SideBySideAt(439.5), "two fields are stacked below 440 px");
    }

    // The preview fits the outline in the 96 px preview box, centred. An outline with fewer than 3 points has no preview.
    private static void CheckPreview(List<string> failures)
    {
        Expect(failures, SupportsPage.PreviewPoints(null) is null, "the preview of a support without outline must be null");
        Expect(failures, SupportsPage.PreviewPoints(new double[] { 0, 0, 10, 10 }) is null,
            "the preview of an outline with fewer than 3 points must be null");
        Microsoft.UI.Xaml.Media.PointCollection? rectangle = SupportsPage.PreviewPoints(new double[] { -100, -50, 100, -50, 100, 50, -100, 50 });
        Expect(failures, rectangle is not null && rectangle.Count == 4, "a 200 x 100 mm rectangle must give 4 preview points");
        if (rectangle is null || rectangle.Count != 4)
            return;
        Expect(failures, Near(rectangle.Min(p => p.X), 0) && Near(rectangle.Max(p => p.X), 96),
            "the preview of a 200 x 100 mm rectangle must span x 0 to 96 px");
        Expect(failures, Near(rectangle.Min(p => p.Y), 24) && Near(rectangle.Max(p => p.Y), 72),
            "the preview of a 200 x 100 mm rectangle must span y 24 to 72 px");
    }

    private static bool Near(double value, double expected) => Math.Abs(value - expected) <= 0.01;

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("supports editor, " + what);
    }
}
