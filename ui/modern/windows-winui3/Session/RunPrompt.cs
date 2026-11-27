// The prompt of a computation that is running when the window closes or an item it uses is removed (spec 006, FR-015).
// Confirmed, the run is stopped and nothing from it is saved; refused, nothing changes and the run goes on. The callers
// stop the run (PathComputationSession.StopAndDiscardAsync) only after the confirmation.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

internal static class RunPrompt
{
    // A ContentDialog cannot be shown twice at once: a second request while the prompt is open is a refusal.
    private static bool open;

    // Shows the prompt; true when the person chose `confirmText` (the stop), false for Cancel.
    public static async Task<bool> ConfirmStopAsync(XamlRoot root, string content, string confirmText)
    {
        if (open)
            return false;
        var dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "Stop the computation?",
            Content = content + " The computation is stopped, and nothing from it is saved.",
            PrimaryButtonText = confirmText,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close,
        };
        open = true;
        try
        {
            return await dialog.ShowAsync() == ContentDialogResult.Primary;
        }
        finally
        {
            open = false;
        }
    }
}
