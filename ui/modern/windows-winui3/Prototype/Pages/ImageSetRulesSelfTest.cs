// The checks of the anchored nail set rule of an image of type Solid shape (ImageSetRules): such an image may have no anchored set.
// A change to Solid shape and the removal of its last set are allowed, and the Anchored nails tab notes the missing set. The note names
// the String use, because only a String that uses the image needs a set. A photograph needs no set. The checks need no UI.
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
        CheckChangesAllowed(failures);
        CheckNoteText(failures);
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

    // A change of type or a removal may leave an image with no set. That state is allowed, and the rule answers with the note.
    // The editor paths that apply the changes need the UI, so this checks the state they leave.
    private static void CheckChangesAllowed(List<string> failures)
    {
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 0) != null,
            "a change to Solid shape with no anchored set must be allowed and noted");
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 1) == null,
            "a change to Solid shape with an anchored set must be allowed without a note");
        Expect(failures, ImageSetRules.MissingSetNote(Photograph, 0) == null,
            "a change of a photograph with no anchored set must be allowed without a note");
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 0) != null,
            "the removal of the last anchored set of a Solid shape image must be allowed and noted");
        Expect(failures, ImageSetRules.MissingSetNote(SolidShapes, 1) == null,
            "the removal of one of two anchored sets of a Solid shape image must be allowed without a note");
        Expect(failures, ImageSetRules.MissingSetNote(Photograph, 0) == null,
            "the removal of the last anchored set of a photograph must be allowed without a note");
    }

    // The note of a Solid shape image with no set names the String use and the + button that adds a set.
    private static void CheckNoteText(List<string> failures)
    {
        string? note = ImageSetRules.MissingSetNote(SolidShapes, 0);
        Expect(failures, Contains(note, "String"),
            "the note of a Solid shape image with no anchored set must name the String use");
        Expect(failures, Contains(note, "+ button"),
            "the note of a Solid shape image with no anchored set must name the + button that adds a set");
    }

    private static bool Contains(string? text, string part) => text != null && text.Contains(part, StringComparison.Ordinal);

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("image set rules, " + what);
    }
}
