// The dependents dialog (FR-017): a ContentDialog that lists the items a change or a removal takes with
// it (the fixed nail sets, the Strings and the results that depend on the item) and asks "Remove all" or "Cancel".
// The rules (when to ask, what happens on each answer) are ProjectSession.EditWithDependentsAsync; this
// file only shows the dialog. Pages call EditAsync below, never the dialog directly.
// Source: docs/implementation/specs/004-winui3-functional-ui/tasks.md T059, data-model.md "Session".
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

internal static class DependentsDialog
{
    // The ids (tests/ui/automation-ids.md, "Dependents dialog").
    internal const string ConfirmId = "dependents.confirm-button";
    internal const string CancelId = "dependents.cancel-button";
    internal const string ListId = "dependents.results-list";

    // A ContentDialog cannot be shown twice at once: a second request while the dialog is open is a Cancel.
    private static bool open;

    // Runs `call` (the editor call, which gets the editor handle and confirm_dependents) on the session
    // with the confirmation: nothing is asked when no result depends on the change. `description` is the
    // change in words, for example "Removing the frame \"Heart\"", and `title` the dialog title (null for
    // "Remove the dependent results?"). A result that is Cancelled was refused by the person: nothing changed
    // and nothing is to be reported. A question refused because another dialog is open is a refusal with its reason.
    internal static async Task<SessionResult> EditAsync(XamlRoot root, ProjectSession session, Func<nint, int, int> call,
                                                        int kind, uint id, DependentsChange change, string description, string? title = null)
    {
        // The removal of an item a running computation uses asks first (FR-015), after the dependents dialog.
        Func<Task<bool>>? stopRun = change == DependentsChange.Remove && PathComputationSession.Shared.Uses(kind, id)
            ? () => ConfirmStopRunAsync(root, description)
            : null;
        try
        {
            return await session.EditWithDependentsAsync(call, kind, id, change,
                                                         items => ShowQuestionAsync(root, description, items, title: title), stopRun);
        }
        catch (DialogBusyException)
        {
            return SessionResult.Fail(ProjectSession.ErrRefused, OtherDialogReason, ProjectSession.LeftAsIs);
        }
    }

    // The reason a question is refused while another dialog is open (Q22): the page shows it in its message area.
    internal const string OtherDialogReason = "Close the open dialog first, then save again.";

    // Raised when the question cannot be shown because another dialog is open. Nothing is asked and nothing is changed.
    private sealed class DialogBusyException : Exception
    {
        public DialogBusyException(Exception? cause = null) : base("Another dialog is open.", cause) { }
    }

    // The prompt of a removal during a run: confirmed, the run is stopped and nothing from it is saved.
    private static async Task<bool> ConfirmStopRunAsync(XamlRoot root, string description)
    {
        bool stop = await RunPrompt.ConfirmStopAsync(root, description + ". A computation is running that uses it.",
                                                     "Stop and remove");
        if (stop)
            await PathComputationSession.Shared.StopAndDiscardAsync();
        return stop;
    }

    // Shows the dialog; true when the person chose the primary button. Escape counts as Cancel. The optional texts
    // default to the removal wording: `bodyText` replaces the default body ("<description>. These will be removed
    // with it:"), `title`, `primaryText` and `cancelText` replace the title and the button texts.
    internal static async Task<bool> AskAsync(XamlRoot root, string description, IReadOnlyList<DependentItem> items,
                                              string? title = null, string? bodyText = null,
                                              string primaryText = "Remove all", string cancelText = "Cancel")
    {
        try
        {
            return await ShowQuestionAsync(root, description, items, title, bodyText, primaryText, cancelText);
        }
        catch (DialogBusyException)
        {
            return false;
        }
    }

    // The dialog itself. Throws DialogBusyException when another dialog is open.
    private static async Task<bool> ShowQuestionAsync(XamlRoot root, string description, IReadOnlyList<DependentItem> items,
                                                      string? title, string? bodyText = null,
                                                      string primaryText = "Remove all", string cancelText = "Cancel")
    {
        if (open)
            throw new DialogBusyException();
        var list = new StackPanel { Spacing = 4 };
        AutomationProperties.SetAutomationId(list, ListId);
        AutomationProperties.SetName(list, "Items that will be removed");
        foreach (string line in ListLines(items))
            list.Children.Add(new TextBlock { Text = line, TextWrapping = TextWrapping.Wrap });
        var body = new StackPanel { Spacing = 12 };
        body.Children.Add(new TextBlock
        {
            Text = bodyText ?? description + ". These will be removed with it:",
            TextWrapping = TextWrapping.Wrap,
        });
        body.Children.Add(new ScrollViewer { MaxHeight = 240, Content = list });

        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = title ?? "Remove the dependent results?",
            Content = body,
            PrimaryButtonText = primaryText,
            CloseButtonText = cancelText,
            DefaultButton = ContentDialogButton.Close,
        };
        // The buttons are parts of the dialog template: they are named once they exist. The Opened event can come
        // before the template is built, so the layout of the dialog names them again until both carry their id.
        void NameButtons()
        {
            UnsavedPrompt.Name(dialog, "PrimaryButton", ConfirmId, primaryText);
            UnsavedPrompt.Name(dialog, "CloseButton", CancelId, cancelText);
        }
        void NameWhenBuilt(object? sender, object args)
        {
            NameButtons();
            if (UnsavedPrompt.HasId(dialog, "PrimaryButton", ConfirmId) && UnsavedPrompt.HasId(dialog, "CloseButton", CancelId))
                dialog.LayoutUpdated -= NameWhenBuilt;
        }
        dialog.Opened += (sender, args) => NameButtons();
        dialog.LayoutUpdated += NameWhenBuilt;
        open = true;
        try
        {
            return await dialog.ShowAsync() == ContentDialogResult.Primary;
        }
        catch (Exception failure) when (failure is COMException || failure is InvalidOperationException)
        {
            // Another dialog is open (the report of an Open, for one): the change is not asked, so it is not made.
            throw new DialogBusyException(failure);
        }
        finally
        {
            open = false;
        }
    }

    // One line per dependent, in the order given.
    internal static IReadOnlyList<string> ListLines(IReadOnlyList<DependentItem> items)
    {
        var lines = new List<string>(items.Count);
        foreach (DependentItem item in items)
            lines.Add(ItemText(item));
        return lines;
    }

    internal static string ItemText(DependentItem item) =>
        item.Name.Length > 0
            ? item.KindText + " \"" + item.Name + "\""
            : item.KindText + " " + item.Id.ToString(CultureInfo.InvariantCulture);
}
