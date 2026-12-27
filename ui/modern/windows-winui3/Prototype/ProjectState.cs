// The state of the project shown by the pages: the title and whether there are unsaved changes. The project is
// Session (spec 004), and the pages read it here.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype;

internal static class ProjectState
{
    static ProjectState()
    {
        // A change of the session (dirty flag, title) refreshes the shell.
        Session.Changed += (sender, e) => Changed?.Invoke(null, EventArgs.Empty);
        // The progress dialog of Open, Validate and Save, with Cancel, on whatever page is shown.
        OperationProgress.Attach(Session);
    }

    // The real project of the application; the unsaved-changes prompt (Session/UnsavedPrompt.cs) works on it.
    public static ProjectSession Session { get; } = new ProjectSession();

    // Raised when the title or the dirty flag changes, so that the shell can refresh its title and its badge.
    public static event EventHandler? Changed;

    // The title of the open project; "Untitled project" while there is none or its title is empty.
    public static string Title =>
        Session.HasProject && Session.Title.Length > 0 ? Session.Title : ProjectCommands.UntitledTitle;

    // Unsaved changes of the open project.
    public static bool IsDirty => Session.IsDirty;

    // The check run by the window close (Prototype/ShellWindow.xaml.cs). True when the close may go on: nothing is unsaved, or
    // Save succeeded or Discard was chosen. A failed save or a Cancel keeps the project and the window.
    public static async Task<bool> ConfirmDiscardAsync(XamlRoot root)
    {
        await Session.WaitIdleAsync();
        if (!Session.IsDirty)
            return true;
        return (await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded;
    }

    // Asks before a change that deletes the results computed from it. Nothing is asked when no result depends on it.
    // Transitional, for the pages that are not on the session yet: they know only a count, so the dialog of the
    // session (Session/DependentsDialog.cs, the one EditWithDependentsAsync uses) lists "Result 1", "Result 2"...
    // The pages bound to the session call DependentsDialog.EditAsync instead and this method goes away with the
    // last of them.
    public static async Task<bool> ConfirmDependentResultsAsync(XamlRoot root, string change, int dependentResults)
    {
        if (dependentResults <= 0)
            return true;

        var items = new List<DependentItem>();
        for (int i = 1; i <= dependentResults; i++)
            items.Add(new DependentItem(Native.KindResult, (uint)i, string.Empty));
        return await DependentsDialog.AskAsync(root, change, items);
    }
}
