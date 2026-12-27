// The checks of the navigation rules that need no UI: which tab is not available and why, when an open editor can be
// left, the colour of the Spools icon on each theme, and the section a new project opens. Called by Settings.SelfTest. Each failing
// check is added to the list as a sentence.
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class NavigationSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckUnavailableTabs(failures);
        CheckEditorLeave(failures);
        CheckCommits(failures);
        CheckReturnToList(failures);
        CheckSpoolIconColour(failures);
        CheckStartSection(failures);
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

    // A new project opens the Supports page. Adding an object opens no other section (the list and the tabs do).
    private static void CheckStartSection(List<string> failures)
    {
        Expect(failures, FirstRunFlow.StartSection == "supports", "a new project opens the Supports page");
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

    // The title returns to the list as a click on the tab does: the list opens only when the editor is left.
    private static void CheckReturnToList(List<string> failures)
    {
        var refused = new FakeEditor(leaves: false);
        EditorLeave.ReturnToListAsync(refused).GetAwaiter().GetResult();
        Expect(failures, refused.ListShown == 0, "an editor that is refused must keep the list closed");

        var left = new FakeEditor(leaves: true);
        EditorLeave.ReturnToListAsync(left).GetAwaiter().GetResult();
        Expect(failures, left.ListShown == 1, "an editor that is left must show the list once");
    }

    // An editor tab that answers the leave with a fixed value and counts the lists it shows.
    private sealed class FakeEditor : IEditorTab
    {
        private readonly bool _leaves;

        public FakeEditor(bool leaves)
        {
            _leaves = leaves;
        }

        public int ListShown { get; private set; }

        public bool EditorOpen => true;

        public Task<bool> TryLeaveEditorAsync() => Task.FromResult(_leaves);

        public Task<bool> CommitPendingAsync() => Task.FromResult(_leaves);

        public void ShowList() => ListShown++;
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

    // A save stops when a pending value is refused. It goes on when every value is stored, or when no value is pending.
    private static void CheckCommits(List<string> failures)
    {
        Expect(failures, EditorLeave.CommitsStored(new bool[0]), "a save with no pending value does not go on");
        Expect(failures, EditorLeave.CommitsStored(new[] { true, true }), "a save with every value stored does not go on");
        Expect(failures, !EditorLeave.CommitsStored(new[] { true, false }), "a save goes on after a refused value");
    }

    private static void Expect(List<string> failures, bool passed, string what)
    {
        if (!passed)
            failures.Add("navigation, " + what);
    }
}
