// The state of the project shown by the prototype pages: their title and whether they have unsaved changes.
// Nothing is read from or written to a file by the prototype flag: Save only clears it. The real project
// is Session (spec 004); the pages move onto it page by page.
using System;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Prototype;

internal static class ProjectState
{
    private static string _title = "Untitled project";
    private static bool _prototypeDirty;

    static ProjectState()
    {
        // A change of the real session (dirty flag, title) refreshes the shell like a change of the flag.
        Session.Changed += (sender, e) => Changed?.Invoke(null, EventArgs.Empty);
    }

    // The real project of the application; the unsaved-changes prompt (Session/UnsavedPrompt.cs) works on it.
    public static ProjectSession Session { get; } = new ProjectSession();

    // Raised when the title or the dirty flag changes, so that the shell can refresh its title and its badge.
    public static event EventHandler? Changed;

    public static string Title
    {
        get => _title;
        set
        {
            if (value == _title)
                return;
            _title = value;
            Changed?.Invoke(null, EventArgs.Empty);
        }
    }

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

    // Transitional (T033 moves the Project page onto Session and removes this method): the check run
    // before every action that leaves the project, with the dialog of Session/UnsavedPrompt.cs. For the
    // real session, true only when Save succeeded or Discard was chosen (a failed save or a Cancel
    // stops the action and keeps the project). For the prototype flag, true for Save and Discard (the
    // caller clears the flag as before) and false for Cancel. Nothing is asked without unsaved changes.
    public static async Task<bool> ConfirmDiscardAsync(XamlRoot root)
    {
        await Session.WaitIdleAsync();
        if (Session.IsDirty)
            return (await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded;
        if (!_prototypeDirty)
            return true;
        return await UnsavedPrompt.AskAsync(root, _title) != UnsavedChoice.Cancel;
    }

    // Asks before a change that deletes the results computed from it. Nothing is asked when no result depends on it.
    public static async Task<bool> ConfirmDependentResultsAsync(XamlRoot root, string change, int dependentResults)
    {
        if (dependentResults <= 0)
            return true;

        string body = change + ". " + dependentResults + " result(s) were computed from it and will be deleted.";
        return await Notice.ConfirmAsync(root, "Delete computed results?", body, "Delete results");
    }
}
