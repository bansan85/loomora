// The checks of the navigation rules that need no UI: which tab is not available and why, when an open editor can be
// left, the colour of the Spools icon on each theme, and the first-run flow. Called by Settings.SelfTest. Each failing
// check is added to the list as a sentence.
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class NavigationSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckUnavailableTabs(failures);
        CheckEditorLeave(failures);
        CheckSpoolIconColour(failures);
        CheckFirstRunFlow(failures);
        CheckStringSection(failures);
    }

    // The String tab takes the place of the Nails tab in the Computation part. The Nails and Compute path tabs are gone.
    private static void CheckStringSection(List<string> failures)
    {
        Section? section = Navigation.Find("string");
        Expect(failures, section != null && section.Title == "String", "the String tab must be titled String");
        Expect(failures, section != null && section.Part == Navigation.Computation, "the String tab must be in the Computation part");
        Expect(failures, section != null && section.PageType == typeof(StringPage), "the String tab must open the String page");
        Expect(failures, Navigation.Find("nails") == null, "the Nails tab must be gone");
        Expect(failures, Navigation.Find("compute") == null, "the Compute path tab must be gone");
        int at = Navigation.Sections.ToList().FindIndex(entry => entry.Tag == "string");
        Expect(failures, at > 0 && at + 1 < Navigation.Sections.Count && Navigation.Sections[at - 1].Tag == "network"
               && Navigation.Sections[at + 1].Tag == "workshop",
               "the String tab must take the place of the Nails tab, between Network and Workshop");
    }

    // The first-run flow: a new project opens the Supports page, and the first object of each kind opens the next section. An object
    // that is not the first of its kind changes nothing.
    private static void CheckFirstRunFlow(List<string> failures)
    {
        Expect(failures, FirstRunFlow.StartSection == "supports", "a new project opens the Supports page");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Support, 0) == "images",
               "the first support opens the Images tab");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Image, 0) == "spools",
               "the first image opens the Spools tab");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Spool, 0) == "string",
               "the first spool opens the String list");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Support, 1) == null,
               "a support that is not the first one changes nothing");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Image, 3) == null,
               "an image that is not the first one changes nothing");
        Expect(failures, FirstRunFlow.SectionAfter(FirstRunObject.Spool, 12) == null,
               "a spool that is not the first one changes nothing");
    }

    // The Spools icon is mid-grey on the light theme and white on the dark theme, with no other colour (ShellWindow.SpoolSvg).
    private static void CheckSpoolIconColour(List<string> failures)
    {
        string light = ShellWindow.SpoolSvg(false);
        string dark = ShellWindow.SpoolSvg(true);
        Expect(failures, light.Contains("#555555") && !light.Contains("#FFFFFF"),
               "the Spools icon must be mid-grey (#555555) on the light theme");
        Expect(failures, dark.Contains("#FFFFFF") && !dark.Contains("#555555"),
               "the Spools icon must be white (#FFFFFF) on the dark theme");
    }

    // An open editor is left when nothing is to be saved. Otherwise an invalid input is the reason, before a blocked save.
    private static void CheckEditorLeave(List<string> failures)
    {
        const string busy = "Another operation is in progress.";
        const string invalid = "The name cannot be empty.";
        Expect(failures, EditorLeave.RefusalOf(false, invalid, busy) == null,
               "an editor with nothing to save leaves, whatever the input and the project state");
        Expect(failures, EditorLeave.RefusalOf(true, invalid, busy) == invalid,
               "an invalid input is the reason the editor stays, before a blocked save");
        Expect(failures, EditorLeave.RefusalOf(true, null, busy) == busy,
               "a blocked save is the reason the editor stays, when the input is valid");
        Expect(failures, EditorLeave.RefusalOf(true, null, null) == null,
               "a valid change with no block is saved, so the editor leaves");
    }

    // A tab not available in this version is named by its feature (Session/Unavailable.cs), which gives its reason.
    private static void CheckUnavailableTabs(List<string> failures)
    {
        UnavailableFeature? network = Unavailable.Find("network");
        Expect(failures, network != null && network.Reason.Length > 0, "the Network tab has a feature with a reason");
        Expect(failures, network != null && Navigation.UnavailableReasonOf("network") == network.Reason,
               "the Network tab gives the reason of its feature");
        Expect(failures, Navigation.UnavailableReasonOf("transfer") != null, "the Transfer tab is not available");
        Expect(failures, Navigation.UnavailableReasonOf("supports") == null, "the Supports tab is available");
        Expect(failures, Navigation.UnavailableReasonOf("string") == null, "the String tab is available");
        Expect(failures, Navigation.UnavailableReasonOf(null) == null, "no tag is an unavailable tab");
    }

    private static void Expect(List<string> failures, bool passed, string what)
    {
        if (!passed)
            failures.Add("navigation, " + what);
    }
}
