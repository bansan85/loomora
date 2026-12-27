// The anchored nail set rule of an image of type Solid shape. Such an image may have no anchored set: only a String that uses it
// needs one, and the String page checks that. The Anchored nails tab notes the missing set (MissingSetNote), and the Images list
// warns about it and about a set with no fill (IssuesOf). The rule is pure, so it is tested without the UI (ImageSetRulesSelfTest).
// A photograph needs no set.
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

// An anchored set of an image as the Images list reads it: its name, and the fill its rules hold (null while it has none).
internal sealed record SetFill(string Name, string? Fill);

internal static class ImageSetRules
{
    // The type token of a Solid shape image (images.<id>.adjustments.type).
    private const string SolidShapesToken = "solid_shapes";

    // The note of the Anchored nails tab for a Solid shape image with no set: the image is used in a String only with a set.
    internal const string MissingSetText =
        "A Solid shape image can be used in a String only once it has an anchored nail set. " +
        "The + button beside the Anchored nail set box adds one.";

    // The issue of a Solid shape image with no set, as the Images list shows it.
    internal const string NoSetIssue = "No anchored nail set. A String that uses this image needs one.";

    // Whether an image of type `type` needs an anchored set.
    internal static bool NeedsSet(string type) => type == SolidShapesToken;

    // The note of the Anchored nails tab for an image of type `type` that holds `setCount` sets. Null when no note is due.
    internal static string? MissingSetNote(string type, int setCount) =>
        NeedsSet(type) && setCount == 0 ? MissingSetText : null;

    // The issue of an anchored set with no fill, as the Images list shows it. The name is in straight quotes.
    internal static string NoFillIssue(string setName) => "Anchored nail set \"" + setName + "\" has no fill.";

    // The fills of the sets of image `image` among `sets`, as IssuesOf takes them.
    internal static IReadOnlyList<SetFill> FillsOf(IEnumerable<AnchoredSetEntry> sets, uint image) =>
        sets.Where(set => set.Image == image).Select(set => new SetFill(set.Name, set.Placement)).ToList();

    // The issues of image `image` from the sets of the read API (null when the read failed: no issue is shown then).
    internal static IReadOnlyList<string> IssuesOfListing(string type, IReadOnlyList<AnchoredSetEntry>? sets, uint image) =>
        sets == null ? new List<string>() : IssuesOf(type, FillsOf(sets, image));

    // The issues of an image of type `type` with the anchored sets `sets`, in the order of the rules: a Solid shape image with no set,
    // then each set with no fill. Empty when the image has no issue. An issue is a warning only: nothing is refused on it.
    internal static IReadOnlyList<string> IssuesOf(string type, IReadOnlyList<SetFill> sets)
    {
        var issues = new List<string>();
        if (NeedsSet(type) && sets.Count == 0)
            issues.Add(NoSetIssue);
        issues.AddRange(sets.Where(set => set.Fill == null).Select(set => NoFillIssue(set.Name)));
        return issues;
    }
}
