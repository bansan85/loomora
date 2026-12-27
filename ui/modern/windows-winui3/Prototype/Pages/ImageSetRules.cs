// The anchored nail set rule of an image of type Solid shape. Such an image may have no anchored set: only a String that uses it
// needs one, and the String page checks that. The Anchored nails tab notes the missing set (MissingSetNote). The rule is pure, so
// it is tested without the UI (ImageSetRulesSelfTest). A photograph needs no set.
namespace Loomora.WinUI.Prototype.Pages;

internal static class ImageSetRules
{
    // The type token of a Solid shape image (images.<id>.adjustments.type).
    private const string SolidShapesToken = "solid_shapes";

    // The note of the Anchored nails tab for a Solid shape image with no set: the image is used in a String only with a set.
    internal const string MissingSetText =
        "A Solid shape image can be used in a String only once it has an anchored nail set. " +
        "The + button beside the Anchored nail set box adds one.";

    // Whether an image of type `type` needs an anchored set.
    internal static bool NeedsSet(string type) => type == SolidShapesToken;

    // The note of the Anchored nails tab for an image of type `type` that holds `setCount` sets. Null when no note is due.
    internal static string? MissingSetNote(string type, int setCount) =>
        NeedsSet(type) && setCount == 0 ? MissingSetText : null;
}
