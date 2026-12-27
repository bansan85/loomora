// The checks of the anchored nail set rule of an image of type Solid shape (ImageSetRules): such an image may have no anchored set.
// A change to Solid shape and the removal of its last set are allowed, and the Anchored nails tab notes the missing set. The note names
// the String use, because only a String that uses the image needs a set. A photograph needs no set. The issues of an image in the
// Images list (IssuesOf) follow the same rule, and a set with no fill, also for the sets the read API lists. The checks need no UI.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using Loomora.WinUI.Session;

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
        CheckSolidWithoutSetIssue(failures);
        CheckSolidWithFilledSetNoIssue(failures);
        CheckSetWithoutFillIssue(failures);
        CheckPhotographWithoutSetNoIssue(failures);
        CheckIssuesFromReadApi(failures);
    }

    // The Images warnings read the sets of the project file (loomora_project_anchored_json), with no editor. A set whose placement is
    // null has no fill, and a Solid shape image with no set of its own has the missing-set issue.
    private static void CheckIssuesFromReadApi(List<string> failures)
    {
        IReadOnlyList<AnchoredSetEntry> noFill = JobsEntry.ParseAnchoredListing(
            "[{\"id\":1,\"name\":\"Ring\",\"image\":2,\"placement\":null}]");
        IReadOnlyList<string> noFillIssues = ImageSetRules.IssuesOf(SolidShapes, ImageSetRules.FillsOf(noFill, 2));
        Expect(failures, noFillIssues.Count == 1 && noFillIssues[0] == ImageSetRules.NoFillIssue("Ring"),
            "a set of the read API with a null placement must have the no-fill issue, which names the set");

        IReadOnlyList<AnchoredSetEntry> filled = JobsEntry.ParseAnchoredListing(
            "[{\"id\":1,\"name\":\"Ring\",\"image\":2,\"placement\":\"edge\"}]");
        Expect(failures, ImageSetRules.IssuesOf(SolidShapes, ImageSetRules.FillsOf(filled, 2)).Count == 0,
            "a set of the read API with the placement edge must have no issue");
        Expect(failures, ImageSetRules.IssuesOfListing(SolidShapes, null, 2).Count == 0,
            "when the read API fails, a Solid shape image must show no set issue rather than a false missing-set issue");

        IReadOnlyList<string> otherImage = ImageSetRules.IssuesOf(SolidShapes, ImageSetRules.FillsOf(filled, 3));
        Expect(failures, otherImage.Count == 1 && otherImage[0] == ImageSetRules.NoSetIssue,
            "a Solid shape image with no set of its own must have the missing-set issue, whatever the sets of other images");
        IReadOnlyList<string> noSets = ImageSetRules.IssuesOf(SolidShapes, ImageSetRules.FillsOf(JobsEntry.ParseAnchoredListing("[]"), 2));
        Expect(failures, noSets.Count == 1 && noSets[0] == ImageSetRules.NoSetIssue,
            "a Solid shape image with no set in an empty read API list must have the missing-set issue");
    }

    // A Solid shape image with no anchored set has one issue, the missing set, as the Images list warns about it.
    private static void CheckSolidWithoutSetIssue(List<string> failures)
    {
        IReadOnlyList<string> issues = ImageSetRules.IssuesOf(SolidShapes, Array.Empty<SetFill>());
        Expect(failures, issues.Count == 1 && issues[0] == ImageSetRules.NoSetIssue,
            "a Solid shape image with no anchored set must have one issue, the missing set");
    }

    // A Solid shape image whose anchored set has a fill has no issue.
    private static void CheckSolidWithFilledSetNoIssue(List<string> failures)
    {
        Expect(failures, ImageSetRules.IssuesOf(SolidShapes, new[] { new SetFill("Anchored nails 1", "edge") }).Count == 0,
            "a Solid shape image whose anchored set has a fill must have no issue");
    }

    // An anchored set with no fill has one issue, which names the set in straight quotes.
    private static void CheckSetWithoutFillIssue(List<string> failures)
    {
        IReadOnlyList<string> issues = ImageSetRules.IssuesOf(SolidShapes, new[] { new SetFill("Anchored nails 1", null) });
        Expect(failures, issues.Count == 1 && issues[0] == ImageSetRules.NoFillIssue("Anchored nails 1"),
            "an anchored set with no fill must have one issue, which names the set");
        Expect(failures, ImageSetRules.NoFillIssue("Anchored nails 1") == "Anchored nail set \"Anchored nails 1\" has no fill.",
            "the issue of a set with no fill must read: Anchored nail set \"<name>\" has no fill.");
    }

    // A photograph with no anchored set has no issue: it needs no set.
    private static void CheckPhotographWithoutSetNoIssue(List<string> failures)
    {
        Expect(failures, ImageSetRules.IssuesOf(Photograph, Array.Empty<SetFill>()).Count == 0,
            "a photograph with no anchored set must have no issue");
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
