// The validation report popup: a ContentDialog that shows the report of an Open (Session/ReportText.cs) with three icon
// buttons in its own header: Copy (the plain text to the clipboard), Export (the plain text to a .txt file) and Close.
// The buttons are in the popup and never in the title bar. The popup is modal. The ids are those of
// tests/ui/automation-ids.md, "Report popup". Thread: the UI thread.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Markup;
using Windows.ApplicationModel.DataTransfer;
using Windows.System;

namespace Loomora.WinUI.Session;

internal static class ReportDialog
{
    private const string LineTemplate =
        "<DataTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'>" +
        "<TextBlock Text='{Binding}' TextWrapping='Wrap' IsTextSelectionEnabled='True' /></DataTemplate>";

    // How long the Copy button shows its check mark.
    private static readonly TimeSpan CopiedFor = TimeSpan.FromMilliseconds(1500);

    // How long after the popup opens the report text is announced.
    private static readonly TimeSpan AnnounceAfter = TimeSpan.FromMilliseconds(300);

    // The tries to show the popup while another dialog is closing, and the wait between two.
    private const int ShowAttempts = 10;
    private static readonly TimeSpan RetryAfter = TimeSpan.FromMilliseconds(150);

    // Completes when the popup of the last ShowAsync call has closed. A ContentDialog cannot be shown twice at once, so a
    // popup waits for the one before it, open or still closing.
    private static Task previousPopup = Task.CompletedTask;

    // Shows the popup for `content` (the report `report` as text) and returns when it is closed. A report that arrives while
    // an earlier popup is open or closing is shown once that popup has closed. A popup that cannot be shown because another
    // dialog is in the way is not an error: nothing is shown and the report stays reachable from the title bar.
    public static async Task ShowAsync(XamlRoot root, SessionReport report, ReportContent content)
    {
        Task before = previousPopup;
        var closed = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        previousPopup = closed.Task;
        try
        {
            await before;
            // Another dialog can still be closing (the progress of the Open that made the report): a popup that was refused,
            // or that returned without ever opening, is tried again a few times, then the report stays reachable from the
            // title bar.
            for (int attempt = 0; attempt < ShowAttempts; attempt++)
            {
                ContentDialog dialog = new ContentDialog { XamlRoot = root };
                dialog.Content = BuildContent(report, content, dialog.Hide, out TextBlock source);
                bool opened = false;
                // The text is set before the popup opens, so no change of it is seen: it is announced once the popup is open
                // and its elements are known to UI Automation.
                dialog.Opened += async (sender, args) =>
                {
                    opened = true;
                    await Task.Delay(AnnounceAfter);
                    LiveRegions.Announce(source);
                };
                try
                {
                    await dialog.ShowAsync();
                }
                catch (Exception failure) when (failure is COMException || failure is InvalidOperationException)
                {
                    // refused: tried again below unless the popup had opened
                }
                if (opened)
                    return;
                await Task.Delay(RetryAfter);
            }
        }
        finally
        {
            closed.SetResult(true);
        }
    }

    private static FrameworkElement BuildContent(SessionReport report, ReportContent content, Action hide,
                                                 out TextBlock source)
    {
        Button copy = IconButton("project.copy-report-button", "Copy report", "Copy the report to the clipboard", Symbol.Copy);
        Button export = IconButton("project.export-report-button", "Export report", "Save the report to a text file", Symbol.Download);
        Button close = IconButton("project.close-report-button", "Close report", "Close (Esc)", Symbol.Cancel);
        close.Click += (sender, args) => hide();
        copy.Click += async (sender, args) => await CopyAsync(copy, content);
        export.Click += async (sender, args) => await ExportAsync(report, content);

        TextBlock title = new TextBlock { Text = "Validation report", VerticalAlignment = VerticalAlignment.Center };
        title.Style = (Style)Application.Current.Resources["SubtitleTextBlockStyle"];
        AutomationProperties.SetHeadingLevel(title, AutomationHeadingLevel.Level2);
        StackPanel icons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4, Children = { copy, export, close } };
        Grid header = new Grid { ColumnSpacing = 16 };
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        header.Children.Add(title);
        header.Children.Add(icons);
        Grid.SetColumn(icons, 1);

        StackPanel body = new StackPanel { Spacing = 12 };
        source = new TextBlock { Text = content.Source, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true };
        AutomationProperties.SetAutomationId(source, "project.report-source-text");
        AutomationProperties.SetLiveSetting(source, AutomationLiveSetting.Polite);
        source.Visibility = content.Source.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        body.Children.Add(source);
        AddSection(body, "Errors", "project.errors-list", "Validation errors", content.Errors);
        AddSection(body, "Warnings", "project.warnings-list", "Validation warnings", content.Warnings);
        AddSection(body, "Notes", "project.notes-list", "Validation notes", content.Notes);

        ScrollViewer scroll = new ScrollViewer { MaxHeight = 360, Content = body, VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
        Grid root = new Grid { Width = 560, RowSpacing = 12 };
        root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        root.Children.Add(header);
        root.Children.Add(scroll);
        Grid.SetRow(scroll, 1);
        AutomationProperties.SetAutomationId(root, "project.report-panel");
        AutomationProperties.SetName(root, "Validation report");
        root.KeyDown += (sender, args) =>
        {
            if (args.Key == VirtualKey.Escape)
                hide();
        };
        return root;
    }

    private static Button IconButton(string id, string name, string tooltip, Symbol symbol)
    {
        Button button = new Button { Content = new SymbolIcon(symbol), Tag = "window" };
        AutomationProperties.SetAutomationId(button, id);
        AutomationProperties.SetName(button, name);
        ToolTipService.SetToolTip(button, tooltip);
        return button;
    }

    // A heading and the list of lines; both are left out when there is no line.
    private static void AddSection(StackPanel body, string heading, string listId, string listName,
                                   System.Collections.Generic.IReadOnlyList<string> lines)
    {
        if (lines.Count == 0)
            return;
        TextBlock title = new TextBlock { Text = heading };
        title.Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"];
        AutomationProperties.SetHeadingLevel(title, AutomationHeadingLevel.Level3);
        ItemsControl list = new ItemsControl
        {
            ItemsSource = lines,
            ItemTemplate = (DataTemplate)XamlReader.Load(LineTemplate),
        };
        AutomationProperties.SetAutomationId(list, listId);
        AutomationProperties.SetName(list, listName);
        body.Children.Add(title);
        body.Children.Add(list);
    }

    // Puts the plain text on the clipboard. The icon turns into a check mark for a moment.
    private static async Task CopyAsync(Button button, ReportContent content)
    {
        try
        {
            DataPackage package = new DataPackage();
            package.SetText(content.ToPlainText());
            Clipboard.SetContent(package);
            Clipboard.Flush();
        }
        catch (COMException failure)
        {
            Notice.Error("Copy of the report", "The clipboard cannot be written (" + failure.Message.Trim() + ").",
                         "The report was not copied.", "Try again, or export the report to a file.");
            return;
        }
        button.Content = new SymbolIcon(Symbol.Accept);
        await Task.Delay(CopiedFor);
        button.Content = new SymbolIcon(Symbol.Copy);
    }

    // Writes the plain text to a file the person chooses. A cancelled picker is not an error.
    private static async Task ExportAsync(SessionReport report, ReportContent content)
    {
        nint handle = ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
        string? path = await Pickers.PickSaveFileAsync(handle, ReportText.SuggestedFileName(report), "Text file", ".txt");
        if (path == null)
            return;
        try
        {
            await File.WriteAllTextAsync(path, content.ToPlainText(), new UTF8Encoding(false));
        }
        catch (Exception failure) when (failure is IOException || failure is UnauthorizedAccessException)
        {
            Notice.Error("Export of the report to \"" + Path.GetFileName(path) + "\"", failure.Message.Trim(),
                         "The report was not written.", "Choose another file, or check that the folder can be written.");
            return;
        }
        ShellWindow.Current?.Notify("Report saved to \"" + Path.GetFileName(path) + "\".");
    }
}
