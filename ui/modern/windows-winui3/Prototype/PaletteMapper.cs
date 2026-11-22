// Colours of the target image, derived from the spools (no user choice). Pure functions: nothing is applied to an image.
// Not called by the pages yet: the forcing of an image to the spool colours is still to be wired.
using System;
using System.Collections.Generic;
using System.Linq;
using Color = Windows.UI.Color;

namespace Loomora.WinUI.Prototype;

internal static class PaletteMapper
{
    // A spool is light when its luminance is above this value (0 black to 1 white).
    private const double LightThreshold = 0.7;

    // Black support when every spool is light (it shows against them); white support otherwise.
    public static Color DeriveSupport(IReadOnlyList<Color> spools)
    {
        bool allLight = spools.All(spool => Luminance(spool) > LightThreshold);
        return allLight ? Color.FromArgb(255, 0, 0, 0) : Color.FromArgb(255, 255, 255, 255);
    }

    // The palette colour nearest to c, by squared distance in RGB.
    public static Color Nearest(Color c, IReadOnlyList<Color> palette)
    {
        if (palette.Count == 0)
            throw new ArgumentException("The palette is empty.", nameof(palette));

        Color best = palette[0];
        long bestDistance = long.MaxValue;
        foreach (Color candidate in palette)
        {
            long dr = c.R - candidate.R;
            long dg = c.G - candidate.G;
            long db = c.B - candidate.B;
            long distance = dr * dr + dg * dg + db * db;
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = candidate;
            }
        }
        return best;
    }

    // The support colour first, then the spool colours, without duplicates.
    public static IReadOnlyList<Color> TargetPalette(Color support, IReadOnlyList<Color> spools)
    {
        List<Color> palette = new List<Color> { support };
        foreach (Color spool in spools)
        {
            if (!palette.Contains(spool))
                palette.Add(spool);
        }
        return palette;
    }

    // "#RRGGBB" to an opaque colour. The samples always use that form.
    public static Color FromHex(string hex)
    {
        int value = Convert.ToInt32(hex.TrimStart('#'), 16);
        return Color.FromArgb(255, (byte)(value >> 16), (byte)(value >> 8), (byte)value);
    }

    // Relative luminance on the sRGB values (0 to 1), without gamma correction.
    private static double Luminance(Color c)
    {
        return (0.2126 * c.R + 0.7152 * c.G + 0.0722 * c.B) / 255.0;
    }
}
