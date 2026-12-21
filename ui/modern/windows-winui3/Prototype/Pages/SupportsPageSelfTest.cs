// The checks of the Supports editor that need no UI: the width of the options column is the one of App.xaml
// (SupportOptionsWidth), two fields of a pair share a row from that width and not below it, and the outline of a support
// is the accent colour where it reads on the fill, else black or white (SupportStore.OutlineColour), and it is drawn 2 px wide
// (DrawingStyle.SupportThickness). The preview of a support fits its outline in the 96 px preview box
// (SupportsPage.PreviewPoints). Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Animation;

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
