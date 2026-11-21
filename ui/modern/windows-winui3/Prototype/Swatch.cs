// Colour swatches of the prototype: the real colour of a spool, drawn as a brush.
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

internal static class Swatch
{
    // Accepts "#RRGGBB" only; the samples always use that form.
    public static SolidColorBrush Of(string hex)
    {
        int value = System.Convert.ToInt32(hex.TrimStart('#'), 16);
        byte red = (byte)(value >> 16);
        byte green = (byte)(value >> 8);
        byte blue = (byte)value;
        return new SolidColorBrush(Windows.UI.Color.FromArgb(255, red, green, blue));
    }
}
