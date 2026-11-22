// The state of the project shown by the prototype: its title and whether it has unsaved changes.
// Nothing is read from or written to a file: Save only clears the dirty flag.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class ProjectState
{
    private static string _title = "Untitled project";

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

    public static bool IsDirty { get; private set; }

    public static void MarkDirty()
    {
        IsDirty = true;
        Changed?.Invoke(null, EventArgs.Empty);
    }

    // Called after Save: the project has no unsaved change left.
    public static void MarkClean()
    {
        IsDirty = false;
        Changed?.Invoke(null, EventArgs.Empty);
    }

    // Asks before an action that would lose unsaved changes. Save and Discard return true (the caller decides what
    // to do with the changes); Cancel returns false. Without unsaved changes nothing is asked.
    public static async Task<bool> ConfirmDiscardAsync(XamlRoot root)
    {
        if (!IsDirty)
            return true;

        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Unsaved changes",
            Content = "The project \"" + _title + "\" has changes that are not saved.",
            PrimaryButtonText = "Save",
            SecondaryButtonText = "Discard",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        ContentDialogResult result = await dialog.ShowAsync();
        return result == ContentDialogResult.Primary || result == ContentDialogResult.Secondary;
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
