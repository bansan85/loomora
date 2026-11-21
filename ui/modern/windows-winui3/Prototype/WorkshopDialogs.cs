// Dialogs of the workshop: rename a result, and the unweaving wizard of §10.3.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class WorkshopDialogs
{
    // Asks for a new name, pre-filled with the current one. Returns null when cancelled or left empty.
    public static async Task<string?> RenameAsync(XamlRoot root, string current)
    {
        TextBox box = new TextBox { Text = current, MinWidth = 320 };
        AutomationProperties.SetName(box, "New name of the result");
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Rename the result",
            Content = box,
            PrimaryButtonText = "Rename",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        ContentDialogResult result = await dialog.ShowAsync();
        if (result != ContentDialogResult.Primary)
            return null;
        string name = box.Text.Trim();
        return name.Length == 0 ? null : name;
    }
}
