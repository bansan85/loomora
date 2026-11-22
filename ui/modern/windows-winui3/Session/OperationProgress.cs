// The progress dialog of the running session operation (Open, Validate, Save, the first-edit read): one
// for the whole application, so that Ctrl+S on any page shows it as well as the buttons of the Project
// page. It appears only when the operation lasts (a small file opens or saves at once, with no flicker),
// shows the percentage when the backend gives a total, and its Cancel stops the operation: the project and
// the previous file stay as they were. It closes by itself when the operation ends. The work runs on a
// worker thread and reports through the session on the UI context, so the dialog keeps updating and the
// UI thread is never blocked by a large project.
using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

internal static class OperationProgress
{
    private static readonly TimeSpan ProgressDelay = TimeSpan.FromMilliseconds(400);

    private static ProjectSession? session;
    private static ContentDialog? dialog;
    private static ProgressBar? bar;
    private static TextBlock? text;
    private static SessionOperation? shownFor;

    // Listens to the session once; called when the session is created.
    internal static void Attach(ProjectSession target)
    {
        session = target;
        target.OperationChanged += (sender, e) => OperationChanged();
    }

    private static void OperationChanged()
    {
        SessionOperation? operation = session?.Operation;
        if (operation == null)
        {
            shownFor = null;
            dialog?.Hide();
            return;
        }
        if (!ReferenceEquals(shownFor, operation))
        {
            shownFor = operation;
            _ = ShowAsync(operation);
            return;
        }
        Update(operation);
    }

    private static async Task ShowAsync(SessionOperation operation)
    {
        await Task.Delay(ProgressDelay);
        if (session == null || !ReferenceEquals(session.Operation, operation) || dialog != null)
            return;
        XamlRoot? root = (ShellWindow.Current?.Content as FrameworkElement)?.XamlRoot;
        if (root == null)
            return;
        text = new TextBlock { TextWrapping = TextWrapping.Wrap };
        bar = new ProgressBar { IsIndeterminate = true, Minimum = 0, Maximum = 100 };
        AutomationProperties.SetAutomationId(bar, "progress.operation-progress");
        AutomationProperties.SetName(bar, operation.Name + " the file");
        ContentDialog shown = new ContentDialog
        {
            XamlRoot = root,
            Title = operation.Name + " the file",
            Content = new StackPanel { Spacing = 12, Children = { text, bar } },
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close,
        };
        shown.Opened += (s, args) => UnsavedPrompt.Name(shown, "CloseButton", "progress.cancel-button", "Cancel");
        Update(operation);
        dialog = shown;
        try
        {
            await shown.ShowAsync();
            // Closed with Cancel or Escape while the operation still runs: stop it. When the operation
            // itself ended, the session has no operation any more and nothing is asked.
            if (ReferenceEquals(session.Operation, operation))
                session.CancelOperation();
        }
        catch (Exception ex) when (ex is COMException || ex is InvalidOperationException)
        {
            // Another dialog is open: the operation runs without one and ends by itself.
        }
        finally
        {
            dialog = null;
            bar = null;
            text = null;
        }
    }

    private static void Update(SessionOperation operation)
    {
        if (text == null || bar == null)
            return;
        string name = "\"" + Path.GetFileName(operation.Path) + "\"";
        if (operation.CancelRequested)
        {
            text.Text = operation.Name == "Saving"
                ? "Cancelling. The previous file stays as it is."
                : "Cancelling. The current project stays as it is.";
            return;
        }
        text.Text = operation.Name + " " + name + "...";
        if (operation.Total > 0)
        {
            bar.IsIndeterminate = false;
            bar.Value = Math.Min(100.0, 100.0 * operation.Done / operation.Total);
            text.Text += " " + ((int)bar.Value).ToString(CultureInfo.InvariantCulture) + "%";
        }
    }
}
