// The state of the project shown by the pages: the title and whether there are unsaved changes. The real
// project is Session (spec 004); the pages move onto it page by page, and the prototype flag below only
// covers the pages that are not on it yet. Nothing is read from or written to a file by that flag.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype;

internal static class ProjectState
{
    private static bool _prototypeDirty;

    static ProjectState()
    {
        // A change of the real session (dirty flag, title) refreshes the shell like a change of the flag.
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

    // Unsaved changes: those of the real session, or those of the prototype pages that are not on it yet.
    public static bool IsDirty => Session.IsDirty || _prototypeDirty;

    public static void MarkDirty()
    {
        _prototypeDirty = true;
        Changed?.Invoke(null, EventArgs.Empty);
    }

    // Called after Save: the prototype pages have no unsaved change left.
    public static void MarkClean()
    {
        _prototypeDirty = false;
        Changed?.Invoke(null, EventArgs.Empty);
    }

    // Transitional: the check run by the window close (Prototype/ShellWindow.xaml.cs), the one caller left.
    // The title bar, the Home page and the shortcuts use Session/UnsavedPrompt.cs through Session/ProjectCommands.cs.
    // It stays while pages that are not on the session (Images, Supports, Nail layouts, Spools, Compute
    // nails, Workshop) still set the prototype flag. For the real session, true only when Save succeeded
    // or Discard was chosen (a failed save or a Cancel stops the action and keeps the project). For the
    // prototype flag, true for Save and Discard and false for Cancel. Nothing is asked without unsaved changes.
    public static async Task<bool> ConfirmDiscardAsync(XamlRoot root)
    {
        await Session.WaitIdleAsync();
        if (Session.IsDirty)
            return (await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded;
        if (!_prototypeDirty)
            return true;
        return await UnsavedPrompt.AskAsync(root, Title) != UnsavedChoice.Cancel;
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
