// Notices of the prototype: a button with no own behaviour only shows that nothing is connected.
// Nothing here reads, writes or sends anything.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Navigation;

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
