// The checks of the navigation rules that need no UI: which tab is not available and why, when an open editor can be
// left, and the colour of the Spools icon on each theme. Called by Settings.SelfTest; each failing check is added to the
// list as a sentence.
using System.Collections.Generic;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class NavigationSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckUnavailableTabs(failures);
        CheckEditorLeave(failures);
        CheckSpoolIconColour(failures);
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
        Expect(failures, Navigation.UnavailableReasonOf("nails") == null, "the Nails tab is available");
        Expect(failures, Navigation.UnavailableReasonOf(null) == null, "no tag is an unavailable tab");
    }

    private static void Expect(List<string> failures, bool passed, string what)
    {
        if (!passed)
            failures.Add("navigation, " + what);
    }
}
