// The colour dialog of the prototype: a ContentDialog that holds a ColorPicker (spectrum, HEX and RGB inputs, no
// alpha). Pages call PickAsync and store the colour themselves; this file shows the dialog and converts
// "#RRGGBB" text to and from a colour.
using System;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype;

internal static class ColourDialog
{
    // Shows the picker at `currentHex` ("#RRGGBB"; grey when it cannot be read). Returns the colour the person
    // confirmed as "#RRGGBB" in upper case, or null when the dialog was cancelled or closed with Escape.
    // Call on the UI thread, with the XamlRoot of the page that shows the dialog. Only one ContentDialog can be
    // open at a time: the caller does not call this while another dialog is open.
    internal static async Task<string?> PickAsync(XamlRoot xamlRoot, string currentHex)
    {
        var picker = new ColorPicker
        {
            Color = FromHex(currentHex),
            IsColorSpectrumVisible = true,
            IsColorSliderVisible = true,
            IsColorPreviewVisible = true,
            IsColorChannelTextInputVisible = true,
            IsHexInputVisible = true,
            IsAlphaEnabled = false,
            IsAlphaSliderVisible = false,
            IsAlphaTextInputVisible = false,
        };
        var dialog = new ContentDialog
        {
            XamlRoot = xamlRoot,
            Title = "Colour",
            Content = picker,
            PrimaryButtonText = "OK",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        if (await dialog.ShowAsync() != ContentDialogResult.Primary)
            return null;
        return ToHex(picker.Color);
    }

    private static string ToHex(Windows.UI.Color color) => "#" + color.R.ToString("X2") + color.G.ToString("X2") + color.B.ToString("X2");

    // "#RRGGBB" to an opaque colour; grey when it cannot be read.
    private static Windows.UI.Color FromHex(string hex)
    {
        try
        {
            int value = Convert.ToInt32(hex.TrimStart('#'), 16);
            return Windows.UI.Color.FromArgb(255, (byte)(value >> 16), (byte)(value >> 8), (byte)value);
        }
        catch (Exception ex) when (ex is FormatException || ex is OverflowException || ex is ArgumentException)
        {
            return Windows.UI.Color.FromArgb(255, 128, 128, 128);
        }
    }
}
