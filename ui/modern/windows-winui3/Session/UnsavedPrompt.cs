// The unsaved-changes prompt (FR-011): a ContentDialog with the buttons Save, Discard and Cancel, shown
// before New, Open, Close, the window close and the quit when the project has unsaved changes. The
// rules (what each answer does, when the action may go on) are ProjectSession.ResolveUnsavedAsync; this
// file only shows the dialog, offers the Save as picker for a project with no file name yet, and
// reports a failed save in the notice bar. Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md.
using System;
using System.IO;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Session;

internal static class UnsavedPrompt
{
    // The ids of the three buttons (tests/ui/automation-ids.md, "Unsaved prompt").
    internal const string SaveId = "unsaved.save";
    internal const string DiscardId = "unsaved.discard";
    internal const string CancelId = "unsaved.cancel";

    // A ContentDialog cannot be shown twice at once: a second request while the prompt is open is a Cancel.
    private static bool open;

    // Shows the prompt for the project `title` and returns the answer. `consequence`, when set, is added after the
    // question (what the action does to the project). Closing the dialog with the escape key counts as Cancel.
    public static async Task<UnsavedChoice> AskAsync(XamlRoot root, string title, string? consequence = null)
    {
        if (open)
            return UnsavedChoice.Cancel;
        string name = string.IsNullOrWhiteSpace(title) ? "Untitled project" : title;
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Unsaved changes",
            Content = "The project \"" + name + "\" has changes that are not saved." +
                      (consequence == null ? string.Empty : " " + consequence),
            PrimaryButtonText = "Save",
            SecondaryButtonText = "Discard",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        // The buttons are parts of the dialog template: they exist once the dialog is open.
        dialog.Opened += (sender, args) =>
        {
            Name(dialog, "PrimaryButton", SaveId, "Save");
            Name(dialog, "SecondaryButton", DiscardId, "Discard");
            Name(dialog, "CloseButton", CancelId, "Cancel");
        };
        open = true;
        try
        {
            ContentDialogResult result = await dialog.ShowAsync();
            if (result == ContentDialogResult.Primary)
                return UnsavedChoice.Save;
            return result == ContentDialogResult.Secondary ? UnsavedChoice.Discard : UnsavedChoice.Cancel;
        }
        finally
        {
            open = false;
        }
    }

    // The whole check for a session: nothing is asked when there is nothing unsaved. The caller goes on
    // only when the result Succeeded (Save done, or Discard); a cancellation or a failed save stops it
    // and leaves the project as it was. A failed or cancelled save is also shown in the notice bar (a
    // Cancel of the prompt itself is not an error and shows nothing).
    public static async Task<SessionResult> ConfirmAsync(XamlRoot root, ProjectSession session, string? consequence = null)
    {
        bool saving = false;
        SessionResult result = await session.ResolveUnsavedAsync(
            async () =>
            {
                UnsavedChoice choice = await AskAsync(root, session.Title, consequence);
                saving = choice == UnsavedChoice.Save;
                return choice;
            },
            () => SaveAsAsync(session));
        if (saving && (!result.Succeeded || result.Issues.Count > 0))
            Notice.Save(result, session.Path);
        return result;
    }

    // Save as for a project that has never been saved: the picker, then the save. A cancelled picker is
    // a cancelled save (the project stays Dirty).
    private static async Task<SessionResult> SaveAsAsync(ProjectSession session)
    {
        nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
        string? path = await Pickers.PickSaveFileAsync(handle, SuggestedFileName(session.Title),
                                                       "Loomora project", ".loomora");
        if (path == null)
            return SessionResult.Fail(Native.ErrCancelled, "No file was chosen.",
                                      "The project was not saved. The unsaved changes are still in the project.");
        return await session.SaveAsync(path);
    }

    internal static string SuggestedFileName(string title)
    {
        string name = string.IsNullOrWhiteSpace(title) ? "Untitled project" : title.Trim();
        foreach (char invalid in Path.GetInvalidFileNameChars())
            name = name.Replace(invalid, '_');
        return name;
    }

    // True when the button of the dialog template already has this automation id.
    internal static bool HasId(DependencyObject root, string part, string id) =>
        Find(root, part) is FrameworkElement button && AutomationProperties.GetAutomationId(button) == id;

    // Gives a button of the dialog template its automation id and name.
    internal static void Name(DependencyObject root, string part, string id, string name)
    {
        if (Find(root, part) is FrameworkElement button)
        {
            AutomationProperties.SetAutomationId(button, id);
            AutomationProperties.SetName(button, name);
        }
    }

    private static DependencyObject? Find(DependencyObject parent, string name)
    {
        int count = VisualTreeHelper.GetChildrenCount(parent);
        for (int i = 0; i < count; i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(parent, i);
            if (child is FrameworkElement element && element.Name == name)
                return child;
            DependencyObject? found = Find(child, name);
            if (found != null)
                return found;
        }
        return null;
    }
}
