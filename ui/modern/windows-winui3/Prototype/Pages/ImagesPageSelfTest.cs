// The checks of the Images page that need no UI: the sub-tabs of the editor and the tab a new image opens on, the anchored
// fill list with its disabled fills (the fill checks read the core), the range of the maximum number of nails, the refusal to
// leave a new image with no anchored choice, the enabling of Remove image, the reset of the customisation, the threshold of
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
        CheckMaxNails(failures);
        CheckLeaveRefusal(failures);
        CheckRemoveEnabled(failures);
        CheckResetEdits(failures);
        CheckFillResetNotice(failures);
        CheckThreshold(failures);
    }

    // The sub-tabs of the image editor are Source, Customisation and Anchored nails, in this order.
    private static void CheckTabs(List<string> failures)
    {
        Expect(failures,
               Enum.GetValues<ImagesPage.Tab>().SequenceEqual(new[] { ImagesPage.Tab.Source, ImagesPage.Tab.Customisation, ImagesPage.Tab.Anchored }),
               "the sub-tabs of the image editor must be Source, Customisation and Anchored nails, in this order");
    }

    // "+" opens the editor of the new image on Anchored nails. An image opened from the list opens on Source.
    private static void CheckStartTab(List<string> failures)
    {
        Expect(failures, ImagesPage.StartTab(newImage: true) == ImagesPage.Tab.Anchored, "a new image must open on Anchored nails");
        Expect(failures, ImagesPage.StartTab(newImage: false) == ImagesPage.Tab.Source, "an image opened from the list must open on Source");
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

    // A disabled fill shows its reason in parentheses after its name, without the full stop. An allowed fill shows its name alone.
    private static void CheckChoiceText(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(new[]
        {
            new FillAvailability("edge", false, "needs solid shapes.", true),
            new FillAvailability("density", true, string.Empty, true),
            new FillAvailability("motif", true, string.Empty, true),
            new FillAvailability("mesh", true, string.Empty, true),
        }, Array.Empty<string>());
        Expect(failures, Choice(choices, "edge") is { Allowed: false, Text: "Edge (needs solid shapes)" },
               "a disabled fill must show its reason in parentheses after its name");
        Expect(failures, Choice(choices, "density") is { Allowed: true, Text: "Density" }, "an allowed fill must show its name alone");
    }

    // A photograph allows Edge and Density. Motif and Grid following the contours are disabled, each with its reason.
    private static void CheckPhotographFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("photograph"), Array.Empty<string>());
        Expect(failures, Choice(choices, "edge") is { Allowed: true }, "a photograph must allow Edge");
        Expect(failures, Choice(choices, "density") is { Allowed: true }, "a photograph must allow Density");
        AnchoredChoice? motif = Choice(choices, "motif");
        Expect(failures, motif is { Allowed: false } && motif.Text.StartsWith("Motif (", StringComparison.Ordinal) && motif.Text.EndsWith(')')
                         && motif.Text.Length > "Motif ()".Length,
               "Motif must be disabled for a photograph, with its reason");
        AnchoredChoice? mesh = Choice(choices, "mesh");
        Expect(failures, mesh is { Allowed: false } && mesh.Text.StartsWith("Grid following the contours (", StringComparison.Ordinal)
                         && mesh.Text.EndsWith(')') && mesh.Text.Length > "Grid following the contours ()".Length,
               "Grid following the contours must be disabled for a photograph, with its reason");
        Expect(failures, Choice(choices, ImagesPage.NoAnchoredFill) is { Allowed: true },
               "No anchored nails must stay available for a photograph");
    }

    // Solid shapes allow all four anchored fills.
    private static void CheckSolidShapesFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("solid_shapes"), Array.Empty<string>());
        Expect(failures, choices.Skip(1).All(choice => choice.Allowed),
               "solid shapes must allow Edge, Density, Motif and Grid following the contours");
    }

    // While Strings use the image on a support with fixed nails, the four fills are disabled and their reason names those
    // Strings. No anchored nails stays available (spec FR-014a).
    private static void CheckBlockedFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("solid_shapes"),
                                                                           new[] { "Square String", "Round String" });
        Expect(failures, choices.Count == 5 && choices[0].Allowed, "No anchored nails must stay available while Strings block the fills");
        Expect(failures, choices.Skip(1).All(choice => !choice.Allowed),
               "every anchored fill must be disabled while a String uses fixed nails with this image");
        Expect(failures, choices.Skip(1).All(choice => choice.Text.Contains("Square String", StringComparison.Ordinal)
                                                       && choice.Text.Contains("Round String", StringComparison.Ordinal)),
               "the reason of a blocked fill must name the Strings that block it");
    }

    // The maximum number of nails is required, from 5 to 100,000, with 500 by default (spec FR-015).
    private static void CheckMaxNails(List<string> failures)
    {
        Expect(failures, ImagesPage.MaxNailsHint == "Required, 5 to 100,000, default 500",
               "the maximum number of nails must read Required, 5 to 100,000, default 500");
        Expect(failures, ImagesPage.MaxNailsMinimum == 5 && ImagesPage.MaxNailsMaximum == 100000 && ImagesPage.MaxNailsDefault == 500,
               "the maximum number of nails must range from 5 to 100,000 with 500 by default");
    }

    // A new image with no anchored choice cannot leave the editor. The reason names the choice and Remove image, the way
    // out. An image with a choice can leave (spec FR-010).
    private static void CheckLeaveRefusal(List<string> failures)
    {
        string? refusal = ImagesPage.ChoiceRefusal(choiceUnset: true);
        Expect(failures, refusal != null, "the editor of a new image with no anchored choice must refuse to close");
        Expect(failures, refusal != null && refusal.Contains("Remove image", StringComparison.Ordinal),
               "the refusal must name Remove image as the way out");
        Expect(failures, refusal != null && refusal.Contains("anchored nails", StringComparison.OrdinalIgnoreCase),
               "the refusal must name the anchored choice");
        Expect(failures, ImagesPage.ChoiceRefusal(choiceUnset: false) == null, "an editor with an anchored choice must close");
    }

    // Remove image is enabled on an idle page, also for a new image with no anchored choice, because it is the way out of the
    // refusal. It is off while the page is busy.
    private static void CheckRemoveEnabled(List<string> failures)
    {
        Expect(failures, ImagesPage.RemoveImageEnabled(busy: false), "Remove image must be enabled on an idle page");
        Expect(failures, !ImagesPage.RemoveImageEnabled(busy: true), "Remove image must be disabled while the page is busy");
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
