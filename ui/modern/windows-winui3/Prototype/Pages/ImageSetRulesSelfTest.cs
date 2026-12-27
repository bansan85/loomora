// The checks of the anchored nail set rule of an image of type Solid shape (ImageSetRules): such an image needs at least one
// anchored set, so a change of its type to Solid shape without a set is refused, the removal of its last set is refused, and
// the Anchored nails tab notes that it needs one. A photograph needs no set. The checks need no UI.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype.Pages;

internal static class ImageSetRulesSelfTest
{
    private const string SolidShapes = "solid_shapes";
    private const string Photograph = "photograph";

    internal static void Run(List<string> failures)
    {
        CheckSolidNeedsSet(failures);
        CheckTypeChange(failures);
        CheckLastSetRemoval(failures);
        CheckRefusalTexts(failures);
    }

    // A Solid shape image with no anchored set is noted on the Anchored nails tab. One with a set and a photograph are not.
    private static void CheckSolidNeedsSet(List<string> failures)
    {
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 0) != null,
            "a Solid shape image with no anchored set must be noted as needing one");
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 1) == null,
            "a Solid shape image with an anchored set must not be noted");
        Expect(failures, ImageSetRules.MissingSetNote(Photograph, 0) == null,
            "a photograph with no anchored set must not be noted");
    }

    // A change to Solid shape is refused when the image has no set, and allowed when it has one. A change to a photograph is always allowed.
    private static void CheckTypeChange(List<string> failures)
    {
        Expect(failures, ImageSetRules.TypeChangeProblem(SolidShapes, 0) != null,
            "a change to Solid shape with no anchored set must be refused");
        Expect(failures, ImageSetRules.TypeChangeProblem(SolidShapes, 1) == null,
            "a change to Solid shape with an anchored set must be allowed");
        Expect(failures, ImageSetRules.TypeChangeProblem(Photograph, 0) == null,
            "a change to a photograph with no anchored set must be allowed");
    }

    // The removal of the last set of a Solid shape image is refused, the removal of one of two sets is allowed, and a photograph
    // may lose its last set.
    private static void CheckLastSetRemoval(List<string> failures)
    {
        Expect(failures, ImageSetRules.RemovalProblem(SolidShapes, 1) != null,
            "the removal of the last anchored set of a Solid shape image must be refused");
        Expect(failures, ImageSetRules.RemovalProblem(SolidShapes, 2) == null,
            "the removal of one of two anchored sets of a Solid shape image must be allowed");
        Expect(failures, ImageSetRules.RemovalProblem(Photograph, 1) == null,
            "the removal of the last anchored set of a photograph must be allowed");
    }

    // Each refusal names the anchored nail set, so that the person knows what the image needs.
    private static void CheckRefusalTexts(List<string> failures)
    {
        Expect(failures, Names(ImageSetRules.TypeChangeProblem(SolidShapes, 0)),
            "the refusal of a change to Solid shape must name the anchored nail set");
        Expect(failures, Names(ImageSetRules.RemovalProblem(SolidShapes, 1)),
            "the refusal of a removal must name the anchored nail set");
        Expect(failures, Names(ImageSetRules.MissingSetNote(SolidShapes, 0)),
            "the note of a Solid shape image with no set must name the anchored nail set");
    }

    private static bool Names(string? text) => text != null && text.Contains("anchored nail set", StringComparison.Ordinal);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("image set rules, " + what);
    }
}
