// The anchored nail set rule of an image of type Solid shape: such an image needs at least one anchored set. The rule is pure, so it is
// tested without the UI (ImageSetRulesSelfTest). The Images editor checks it before it changes the type or removes a set, and the
// Anchored nails tab notes it. A photograph needs no set.
namespace Loomora.WinUI.Prototype.Pages;

internal static class ImageSetRules
{
    // The type token of a Solid shape image (images.<id>.adjustments.type).
    private const string SolidShapesToken = "solid_shapes";

    // The reasons of the refusals, and the next steps the refusals show. The note is the text of the Anchored nails tab for a Solid
    // shape image with no set.
    internal const string TypeChangeReason = "A Solid shape image needs an anchored nail set, and this image has none.";
    internal const string TypeChangeNextStep = "Add an anchored nail set first, then change the type again.";
    internal const string LastSetReason = "A Solid shape image needs an anchored nail set, and this is its last one.";
    internal const string LastSetUnchanged = "The set is kept.";
    internal const string LastSetNextStep = "Add another anchored nail set first, then remove this one.";
    internal const string MissingSetText =
        "A Solid shape image needs an anchored nail set. Add one with the + button beside the Anchored nail set box.";

    // Whether an image of type `type` needs an anchored set.
    internal static bool NeedsSet(string type) => type == SolidShapesToken;

    // Why an image that holds `setCount` anchored sets cannot change to the type `type`, or null when it can.
    internal static string? TypeChangeProblem(string type, int setCount) =>
        NeedsSet(type) && setCount == 0 ? TypeChangeReason : null;

    // Why the set of an image of type `type` cannot be removed, or null when it can. `setCount` counts the sets before the removal.
    internal static string? RemovalProblem(string type, int setCount) =>
        NeedsSet(type) && setCount == 1 ? LastSetReason : null;

    // The note of the Anchored nails tab: a Solid shape image with no set needs one. Null when no note is due.
    internal static string? MissingSetNote(string type, int setCount) =>
        NeedsSet(type) && setCount == 0 ? MissingSetText : null;
}
