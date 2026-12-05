// Notices of the prototype: a button with no own behaviour only shows that nothing is connected.
// Nothing here reads, writes or sends anything. The error message pattern of FR-037 (reason, what
// stayed unchanged, next step, announced politely) is the one helper Error below.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Navigation;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static class Notice
{
    public const string Disclaimer = "Not connected in this prototype: nothing was run, computed, sent or saved.";

    // Keeps the page alive between visits (state is kept, quickstart C16) and wires its buttons once loaded.
    public static void WireAll(Page page)
    {
        page.NavigationCacheMode = NavigationCacheMode.Required;
        page.Loaded += (sender, e) => Wire(page);
    }

    // Walks the visual tree: plain buttons show the notice, buttons tagged "confirm" ask first,
    // buttons tagged "window" are wired by their page.
    public static void Wire(DependencyObject root)
    {
        int count = VisualTreeHelper.GetChildrenCount(root);
        for (int i = 0; i < count; i++)
        {
            DependencyObject child = VisualTreeHelper.GetChild(root, i);
            if (child is Button button)
            {
                string tag = button.Tag as string ?? "";
                if (tag == "window")
                {
                    // Skipped: the page opens its own window.
                }
                else if (tag == "confirm")
                {
                    button.Click -= OnConfirm;
                    button.Click += OnConfirm;
                }
                else
                {
                    button.Click -= OnPlain;
                    button.Click += OnPlain;
                }
            }
            Wire(child);
        }
    }

    public static string NameOf(Button button)
    {
        string name = AutomationProperties.GetName(button);
        if (!string.IsNullOrEmpty(name))
            return name;
        if (button.Content is string content && content.Length > 0)
            return content;
        return "Action";
    }

    public static void Show(Button button)
    {
        ShellWindow.Current?.Notify("\"" + NameOf(button) + "\". " + Disclaimer);
    }

    // The error pattern of the application (FR-037): what failed and why, what stayed unchanged, and
    // the next step, as one message. Shown in the notice bar, whose live setting is polite, so an
    // assistive technology announces it without interrupting. Every operation that can fail (save,
    // open, validate, export, picture import, nail table import, print, workshop file) uses this
    // helper with its own wording of the three parts.
    public static void Error(string operation, string reason, string unchanged, string nextStep)
    {
        ShellWindow.Current?.Notify(ErrorText(operation, reason, unchanged, nextStep));
    }

    // The text of Error: "<operation> failed. <reason> <unchanged> <next step>" (sentences end with a
    // full stop; a part that is empty is left out, though the three are expected).
    public static string ErrorText(string operation, string reason, string unchanged, string nextStep)
    {
        var text = new StringBuilder(operation).Append(" failed.");
        foreach (string part in new[] { reason, unchanged, nextStep })
        {
            string trimmed = part.Trim();
            if (trimmed.Length == 0)
                continue;
            text.Append(' ').Append(trimmed);
            if (trimmed[trimmed.Length - 1] != '.')
                text.Append('.');
        }
        return text.ToString();
    }

    // Shows the outcome of a save or Save as in the notice bar of the shell (shell.notice-bar): a failure as one error
    // message, a cancellation as a plain notice (it is not an error), and a success with warnings as their count and
    // text, in the words of the Open notice. A successful save without warnings shows nothing. `path` is the file that
    // was written; its name is part of every message, so the person sees which file the message is about.
    public static void Save(SessionResult result, string? path)
    {
        if (!result.Succeeded)
        {
            ShellWindow.Current?.Notify(SaveText(result, path));
            return;
        }
        List<SessionIssue> warnings = result.Issues.Where(issue => !issue.IsError).ToList();
        if (warnings.Count > 0)
            ShellWindow.Current?.Notify(WarningsText(warnings, path));
    }

    // The text of a failed or cancelled save (Save only shows those).
    private static string SaveText(SessionResult result, string? path)
    {
        string name = string.IsNullOrEmpty(path) ? "the project" : "\"" + System.IO.Path.GetFileName(path) + "\"";
        if (result.Cancelled)
            return "Save of " + name + " cancelled. " + result.Unchanged + " Save again when you are ready.";
        return ErrorText("Save of " + name, result.Reason, result.Unchanged, SaveNextStep(result.Code));
    }

    // The text of a successful save with warnings: the count, then up to three of the messages, as the Open notice gives it.
    private static string WarningsText(IReadOnlyList<SessionIssue> warnings, string? path)
    {
        const int Shown = 3;
        string subject = string.IsNullOrEmpty(path) ? "The project" : "Project \"" + System.IO.Path.GetFileName(path) + "\"";
        var text = new StringBuilder(subject).Append(" saved with ")
            .Append(warnings.Count.ToString(CultureInfo.InvariantCulture))
            .Append(warnings.Count == 1 ? " warning: " : " warnings: ");
        for (int i = 0; i < warnings.Count && i < Shown; i++)
        {
            if (i > 0)
                text.Append(' ');
            string message = warnings[i].Message.Trim();
            text.Append(message);
            if (message.Length == 0 || message[message.Length - 1] != '.')
                text.Append('.');
        }
        if (warnings.Count > Shown)
            text.Append(" And ").Append((warnings.Count - Shown).ToString(CultureInfo.InvariantCulture)).Append(" more.");
        return text.ToString();
    }

    // The next step after a failed save, by cause.
    private static string SaveNextStep(int code)
    {
        switch (code)
        {
            case Native.ErrIo:
                return "Check that the folder exists, is not read-only and has enough free space, then save " +
                       "again, or use Save as to choose another place.";
            case Native.ErrNoMemory:
            case Native.ErrTooLargeForPlatform:
                return "Close other applications or remove some content, then save again.";
            case Native.ErrReadOnlyProject:
                return "Use Export to make a copy, because a light project cannot be saved as a full project.";
            case ProjectSession.ErrRefused:
                return "Wait for the other operation to finish, then save again.";
            default:
                return "Save again, or use Save as to write the project to another file.";
        }
    }

    public static async Task<bool> ConfirmAsync(XamlRoot xamlRoot, string title, string body, string primary)
    {
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = xamlRoot,
            Title = title,
            Content = body,
            PrimaryButtonText = primary,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close,
        };
        ContentDialogResult result = await dialog.ShowAsync();
        return result == ContentDialogResult.Primary;
    }

    private static void OnPlain(object sender, RoutedEventArgs e)
    {
        if (sender is Button button)
            Show(button);
    }

    private static async void OnConfirm(object sender, RoutedEventArgs e)
    {
        if (sender is not Button button)
            return;
        bool accepted = await ConfirmAsync(button.XamlRoot, "Confirm \"" + NameOf(button) + "\"?",
            "Nothing is deleted in this prototype.", "Continue");
        if (accepted)
            Show(button);
    }
}
