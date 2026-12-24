// The checks of the Images page that need no UI: the sub-tabs of the editor and the tab it opens on, the anchored
// fill list (the fill checks read the core), the options group of a fill, the range of the maximum number of nails, the reset of the
// customisation, the threshold of
// the image, and the notice of a fill reset on an image type change. Called by Settings.SelfTest. Each failing check is added
// to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class ImagesPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckTabs(failures);
        CheckStartTab(failures);
        CheckAnchoredOrder(failures);
        CheckChoiceText(failures);
        CheckPhotographFills(failures);
        CheckSolidShapesFills(failures);
        CheckBlockedFills(failures);
        CheckFillOptionsHeader(failures);
        CheckMaxNails(failures);
        CheckResetEdits(failures);
        CheckFillResetNotice(failures);
        CheckThreshold(failures);
        CheckWidth(failures);
    }

    // The width of an image is 10 cm when it holds none. A width is valid when it is a finite number above 0 and at most 1000 cm.
    // The height follows the pixel ratio of the image, and a refused width or an image with no pixel width has no height.
    private static void CheckWidth(List<string> failures)
    {
        Expect(failures, ImagesPage.WidthCmOf(null) == 10, "an image with no width must show 10 cm");
        Expect(failures, ImagesPage.WidthCmOf(12.5) == 12.5, "an image with a width must show that width");
        Expect(failures, ImagesPage.WidthProblem(0.001) is null && ImagesPage.WidthProblem(10) is null && ImagesPage.WidthProblem(1000) is null,
               "a width from 0.001 to 1000 cm must be accepted");
        Expect(failures, ImagesPage.WidthProblem(0) is not null && ImagesPage.WidthProblem(-1) is not null,
               "a width of 0 cm or less must be refused");
        Expect(failures, ImagesPage.WidthProblem(1000.5) is not null, "a width above 1000 cm must be refused");
        Expect(failures, ImagesPage.WidthProblem(double.NaN) is not null && ImagesPage.WidthProblem(double.PositiveInfinity) is not null,
               "a width that is not a finite number must be refused");
        Expect(failures, ImagesPage.HeightCmOf(10, 16, 32) == 20, "a 16 by 32 px image 10 cm wide must be 20 cm high");
        Expect(failures, ImagesPage.HeightCmOf(12, 4000, 3000) == 9, "the height must keep the pixel ratio of the image");
        Expect(failures, ImagesPage.HeightCmOf(10, 0, 32) is null, "an image with no pixel width must show no height");
        Expect(failures, ImagesPage.HeightCmOf(0, 16, 32) is null, "a refused width must show no height");
        Expect(failures, ImagesPage.HeightLabel(20) == "Height 20 cm" && ImagesPage.HeightLabel(null) == string.Empty,
               "the height must read Height 20 cm, and nothing when there is none");
    }

    // The sub-tabs of the image editor are Source, Customisation and Anchored nails, in this order.
    private static void CheckTabs(List<string> failures)
    {
        Expect(failures,
               Enum.GetValues<ImagesPage.Tab>().SequenceEqual(new[] { ImagesPage.Tab.Source, ImagesPage.Tab.Customisation, ImagesPage.Tab.Anchored }),
               "the sub-tabs of the image editor must be Source, Customisation and Anchored nails, in this order");
    }

    // The editor of an image opens on Source, a new one as a listed one. Without a stored fill the Fill list shows No anchored
    // nails; a stored fill is shown as it is.
    private static void CheckStartTab(List<string> failures)
    {
        Expect(failures, ImagesPage.StartTab() == ImagesPage.Tab.Source, "the editor of an image must open on Source");
        Expect(failures, ImagesPage.OpeningFill(null) == ImagesPage.NoAnchoredFill,
               "an image with no stored fill must show No anchored nails in the Fill list");
        Expect(failures, ImagesPage.OpeningFill("edge") == "edge", "an image with a stored fill must show that fill");
    }

    // The Fill dropdown lists No anchored nails first, then Edge, Density, Motif and Grid following the contours, whatever
    // the order of the availability list. No anchored nails stays available.
    private static void CheckAnchoredOrder(List<string> failures)
    {
        var fills = new[]
        {
            new FillAvailability("mesh", true, string.Empty, true),
            new FillAvailability("motif", true, string.Empty, true),
            new FillAvailability("density", true, string.Empty, true),
            new FillAvailability("edge", true, string.Empty, true),
        };
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(fills, Array.Empty<string>());
        Expect(failures, choices.Count == 5, "the anchored fill list must hold No anchored nails and the four fills");
        if (choices.Count != 5)
            return;
        Expect(failures, choices[0].Fill == ImagesPage.NoAnchoredFill && choices[0].Text == "No anchored nails" && choices[0].Allowed,
               "No anchored nails must come first, with its name, and stay available");
        Expect(failures, choices.Skip(1).Select(choice => choice.Fill).SequenceEqual(new[] { "edge", "density", "motif", "mesh" }),
               "the anchored fills must follow the order Edge, Density, Motif, Grid following the contours");
        Expect(failures,
               choices.Skip(1).Select(choice => choice.Text).SequenceEqual(new[] { "Edge", "Density", "Motif", "Grid following the contours" }),
               "the anchored fills must show the names Edge, Density, Motif and Grid following the contours");
    }

    // An allowed fill shows its name alone. A fill blocked by fixed nails stays listed, disabled, with the reason in parentheses.
    private static void CheckChoiceText(List<string> failures)
    {
        IReadOnlyList<FillAvailability> allowed = new[]
        {
            new FillAvailability("edge", true, string.Empty, true),
            new FillAvailability("density", true, string.Empty, true),
            new FillAvailability("motif", true, string.Empty, true),
            new FillAvailability("mesh", true, string.Empty, true),
        };
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(allowed, Array.Empty<string>());
        Expect(failures, Choice(choices, "density") is { Allowed: true, Text: "Density" }, "an allowed fill must show its name alone");
        IReadOnlyList<AnchoredChoice> blocked = ImagesPage.AnchoredChoices(allowed, new[] { "Support A" });
        Expect(failures, Choice(blocked, "edge") is { Allowed: false, Text: "Edge (blocked by the fixed nails of \"Support A\")" },
               "a fill blocked by fixed nails must show its reason in parentheses after its name");
    }

    // A photograph allows Edge and Density: the list has no Motif or Grid following the contours entry, and no disabled entry.
    private static void CheckPhotographFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("photograph"), Array.Empty<string>());
        Expect(failures, Choice(choices, "edge") is { Allowed: true }, "a photograph must allow Edge");
        Expect(failures, Choice(choices, "density") is { Allowed: true }, "a photograph must allow Density");
        Expect(failures, Choice(choices, "motif") is null, "a photograph must not list Motif");
        Expect(failures, Choice(choices, "mesh") is null, "a photograph must not list Grid following the contours");
        Expect(failures, choices.All(choice => choice.Allowed), "the Fill list must have no disabled entry for a photograph");
        Expect(failures, Choice(choices, ImagesPage.NoAnchoredFill) is { Allowed: true },
               "No anchored nails must stay available for a photograph");
    }

    // Solid shapes allow Edge, Motif and Grid following the contours, not Density: the list has no Density entry and no disabled entry.
    private static void CheckSolidShapesFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("solid_shapes"), Array.Empty<string>());
        Expect(failures, choices.Select(choice => choice.Fill).SequenceEqual(
                   new[] { ImagesPage.NoAnchoredFill, JobsEntry.PlacementEdge, JobsEntry.PlacementMotif, JobsEntry.PlacementMesh }),
               "solid shapes must list No anchored nails, Edge, Motif and Grid following the contours, and no Density");
        Expect(failures, choices.All(choice => choice.Allowed), "the Fill list of solid shapes must have no disabled entry");
    }

    // While Strings use the image on a support with fixed nails, the fills of the image type are disabled and their reason names
    // those Strings. No anchored nails stays available (spec FR-014a).
    private static void CheckBlockedFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("solid_shapes"),
                                                                           new[] { "Square String", "Round String" });
        Expect(failures, choices.Count == 4 && choices[0].Allowed, "No anchored nails must stay available while Strings block the fills");
        Expect(failures, choices.Skip(1).All(choice => !choice.Allowed),
               "every anchored fill must be disabled while a String uses fixed nails with this image");
        Expect(failures, choices.Skip(1).All(choice => choice.Text.Contains("Square String", StringComparison.Ordinal)
                                                       && choice.Text.Contains("Round String", StringComparison.Ordinal)),
               "the reason of a blocked fill must name the Strings that block it");
    }

    // The options of a fill form their own group, named after the fill. Density, Motif and Grid following the contours have options.
    // No fill, No anchored nails and Edge have none: the group is hidden.
    private static void CheckFillOptionsHeader(List<string> failures)
    {
        Expect(failures, ImagesPage.FillOptionsHeader(null) is null, "no fill chosen must show no options group");
        Expect(failures, ImagesPage.FillOptionsHeader(ImagesPage.NoAnchoredFill) is null, "No anchored nails must show no options group");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementEdge) is null,
               "Edge must show no options group, as the page has no Edge option");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementDensity) == "Density",
               "the options group of Density must be named Density");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementMotif) == "Motif",
               "the options group of Motif must be named Motif");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementMesh) == "Grid following the contours",
               "the options group of Grid following the contours must be named Grid following the contours");
    }

    // The maximum number of nails is required, from 5 to 100,000, with 500 by default (spec FR-015).
    private static void CheckMaxNails(List<string> failures)
    {
        Expect(failures, ImagesPage.MaxNailsHint == "Required, 5 to 100,000, default 500",
               "the maximum number of nails must read Required, 5 to 100,000, default 500");
        Expect(failures, ImagesPage.MaxNailsMinimum == 5 && ImagesPage.MaxNailsMaximum == 100000 && ImagesPage.MaxNailsDefault == 500,
               "the maximum number of nails must range from 5 to 100,000 with 500 by default");
    }

    // Reset all edits returns the rotation, the mirrors, the tones and the filters to their defaults, and leaves the other
    // values alone. Resetting a reset image changes nothing.
    private static void CheckResetEdits(List<string> failures)
    {
        var geometry = new ImageGeometry(-90, true, false);
        var adjustments = new ImageAdjustments(40, -10, 2.2, 3, 128, true, true, "manual");
        (ImageGeometry reset, ImageAdjustments tones) = ImagesPage.ResetEdits(geometry, adjustments);
        Expect(failures, reset == new ImageGeometry(0, false, false), "reset must turn the image back to 0 degrees with no mirror");
        Expect(failures, tones == new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto"),
               "reset must return the tones and the filters to their defaults");
        (ImageGeometry again, ImageAdjustments kept) = ImagesPage.ResetEdits(reset, tones);
        Expect(failures, again == reset && kept == tones, "a reset of a reset image must change nothing");
    }

    // A type change that resets the anchored fill shows "Fill set to <stored fill>. <previous fill> <reason>.". The stored fill
    // is read back from the rules, so the notice names what they hold. No reset, no notice (spec FR-016).
    private static void CheckFillResetNotice(List<string> failures)
    {
        Expect(failures, ImagesPage.FillResetNotice(null, "edge", "needs solid shapes") is null,
               "a type change without a fill reset must show no notice");
        Expect(failures, ImagesPage.FillResetNotice("motif", "edge", "needs solid shapes") == "Fill set to Edge. Motif needs solid shapes.",
               "a reset of Motif must show the notice Fill set to Edge. Motif needs solid shapes.");
        Expect(failures, ImagesPage.FillResetNotice("mesh", "density", "needs solid shapes")
                         == "Fill set to Density. Grid following the contours needs solid shapes.",
               "the notice must name the fill that the stored rules hold, not a fixed one");
        Expect(failures, ImagesPage.FillResetNotice("motif", "edge", "needs solid shapes.") == "Fill set to Edge. Motif needs solid shapes.",
               "the notice must end with one full stop");
    }

    // The threshold is off (null) while its check is off, whatever the slider shows. While the check is on, it is the slider
    // value rounded to a whole number (Math.Round rounds a half to the even neighbour: 127.5 gives 128).
    private static void CheckThreshold(List<string> failures)
    {
        Expect(failures, ImagesPage.ThresholdOf(true, 128) == 128, "an enabled threshold at 128 must be 128");
        Expect(failures, ImagesPage.ThresholdOf(true, 127.5) == 128, "an enabled threshold at 127.5 must round to 128");
        Expect(failures, ImagesPage.ThresholdOf(true, 0) == 0, "an enabled threshold at the bottom of the slider must be 0");
        Expect(failures, ImagesPage.ThresholdOf(true, 255) == 255, "an enabled threshold at the top of the slider must be 255");
        Expect(failures, ImagesPage.ThresholdOf(false, 128) == null, "a disabled threshold must be off whatever the slider");
        Expect(failures, ImagesPage.ThresholdOf(false, 0) == null, "a disabled threshold must be off at 0");
        Expect(failures, ImagesPage.ThresholdOf(false, 255) == null, "a disabled threshold must be off at 255");
    }

    private static AnchoredChoice? Choice(IReadOnlyList<AnchoredChoice> choices, string fill) =>
        choices.FirstOrDefault(choice => choice.Fill == fill);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("images page, " + what);
    }
}
