// The nail source of a String: a fixed nail set of its support, or an anchored nail set of its image, never both.
// The rules of that choice, as pure functions: the choice a change gives, the dropdowns, and the reason a choice is refused.
// The file holds no UI: the String editor shows and saves what these functions return.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype.Pages;

// The nail source of a String. A side with no set is "No nails" when the other side holds a set.
internal readonly record struct NailChoice(uint? Layout, uint? Anchored);

// The sets the chosen support and image offer, and whether the image is a solid shape image.
internal sealed record NailFacts(IReadOnlyList<uint> FixedSets, IReadOnlyList<uint> AnchoredSets, bool Solid);

// The rules of the nail source of a String, as pure functions (the editor shows and saves what they return).
internal static class StringNailRules
{
    internal const string NoNailSourceReason = "The support has no fixed nail set, and the image has no anchored nail set.";
    internal const string FixedNeededReason = "Choose a fixed nail set.";
    internal const string AnchoredNeededReason = "Choose an anchored nail set.";
    internal const string FixedOrAnchoredNeededReason = "Choose a fixed nail set or an anchored nail set.";
    internal const string BothNailSourcesReason = "A String takes a fixed nail set or an anchored nail set, not both.";
    internal const string SolidNoAnchoredReason = "A solid shape image needs an anchored nail set, and this image has none.";
    internal const string SolidFixedReason = "A solid shape image takes an anchored nail set.";
    internal const string NoFixedSetReason = "This support has no fixed nail set.";
    internal const string NoAnchoredSetReason = "This image has no anchored nail set.";
    internal const string AnchoredStartNailReason = "An anchored nail set has no start nail.";

    // The start nail a String keeps: the typed one with a fixed nail set or with no set, none with an anchored set (the core refuses
    // a start nail with an anchored set).
    internal static uint? StartNailOf(NailChoice choice, uint? typed) => choice.Anchored == null ? typed : null;

    // The reason the start nail is disabled, null when it can be typed.
    internal static string? StartNailReason(NailChoice choice) => choice.Anchored == null ? null : AnchoredStartNailReason;

    // A support change selects the only fixed set of the new support (a solid image never takes a fixed set). The anchored
    // side keeps its set when it has one, else it takes the only anchored set of the image.
    internal static NailChoice AfterSupportChange(NailFacts facts, NailChoice current)
    {
        if (!facts.Solid && facts.FixedSets.Count == 1)
            return new NailChoice(facts.FixedSets[0], null);
        return new NailChoice(null, current.Anchored ?? Only(facts.AnchoredSets));
    }

    // An image change: an image with one anchored set takes it (the fixed side goes to No nails). A solid image always takes
    // its anchored side. Otherwise the fixed side keeps its set, else takes the only fixed set of the support.
    internal static NailChoice AfterImageChange(NailFacts facts, NailChoice current)
    {
        uint? anchored = Only(facts.AnchoredSets);
        if (facts.Solid || anchored != null)
            return new NailChoice(null, anchored);
        return new NailChoice(current.Layout ?? Only(facts.FixedSets), null);
    }

    internal static NailChoice AfterFixedSet(uint set) => new NailChoice(set, null);

    internal static NailChoice AfterAnchoredSet(uint set) => new NailChoice(null, set);

    // No nails on the fixed side: the anchored side takes its only set, or none when the image has several or none.
    internal static NailChoice AfterFixedNoNails(NailFacts facts) => new NailChoice(null, Only(facts.AnchoredSets));

    // No nails on the anchored side: the fixed side takes its only set, or none when the support has several or none.
    internal static NailChoice AfterAnchoredNoNails(NailFacts facts) => new NailChoice(Only(facts.FixedSets), null);

    // The fixed dropdown lists sets to choose from: not a solid image, and the support has fixed sets.
    internal static bool FixedBoxEnabled(NailFacts facts) => !facts.Solid && facts.FixedSets.Count > 0;

    // The No nails entry of the fixed dropdown: only when the image has an anchored set to take over.
    internal static bool FixedNoNailsEnabled(NailFacts facts) => !facts.Solid && facts.AnchoredSets.Count > 0;

    // The anchored dropdown is shown always, and lists sets only when the image has some.
    internal static bool AnchoredBoxEnabled(NailFacts facts) => facts.AnchoredSets.Count > 0;

    // The No nails entry of the anchored dropdown: only when the support has a fixed set to take over.
    internal static bool AnchoredNoNailsEnabled(NailFacts facts) => !facts.Solid && facts.FixedSets.Count > 0;

    // The reason the No nails entry of the anchored dropdown is disabled, null when it can be chosen. A solid shape image takes
    // its anchored set. Any other image needs a fixed set on the support to take over.
    internal static string? AnchoredNoNailsReason(NailFacts facts)
    {
        if (AnchoredNoNailsEnabled(facts))
            return null;
        return facts.Solid ? SolidFixedReason : NoFixedSetReason;
    }

    // The fixed dropdown shows No nails when no fixed set is chosen and the other side is a set, or the image is solid, or the
    // support has no set.
    internal static bool FixedShowsNoNails(NailFacts facts, NailChoice choice) =>
        choice.Layout == null && (choice.Anchored != null || facts.Solid || facts.FixedSets.Count == 0);

    // The anchored dropdown shows No nails when no anchored set is chosen and the other side is a set, or the image has no set.
    internal static bool AnchoredShowsNoNails(NailFacts facts, NailChoice choice) =>
        choice.Anchored == null && (choice.Layout != null || facts.AnchoredSets.Count == 0);

    // The reason the nail source is not valid, null when it is valid. Both sides set is refused. A solid shape image needs an
    // anchored set. With no set on either side the reason names what is missing.
    internal static string? RefusalOf(NailFacts facts, NailChoice choice)
    {
        if (choice.Layout != null && choice.Anchored != null)
            return BothNailSourcesReason;
        if (facts.Solid)
        {
            if (choice.Anchored != null)
                return null;
            return facts.AnchoredSets.Count == 0 ? SolidNoAnchoredReason : AnchoredNeededReason;
        }
        if (choice.Layout != null || choice.Anchored != null)
            return null;
        bool fixedSets = facts.FixedSets.Count > 0;
        bool anchoredSets = facts.AnchoredSets.Count > 0;
        if (!fixedSets && !anchoredSets)
            return NoNailSourceReason;
        if (!anchoredSets)
            return FixedNeededReason;
        if (!fixedSets)
            return AnchoredNeededReason;
        return FixedOrAnchoredNeededReason;
    }

    // The only set of a list, or null when the list has none or several.
    private static uint? Only(IReadOnlyList<uint> sets) => sets.Count == 1 ? sets[0] : null;
}
