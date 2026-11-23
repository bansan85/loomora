// Colours of the spools: the palettes of the Spools page (CMYK, grayscale, custom up to 12 colours, every colour
// with a text name) and the colours of the target image derived from the spools (no user choice). Pure
// functions: nothing is applied to an image and nothing is stored here; the project keeps the spools.
// The derivation of the support and the nearest colour are not called by the pages yet: the forcing of an
// image to the spool colours is still to be wired.
using System;
using System.Collections.Generic;
using System.Linq;
using Color = Windows.UI.Color;

namespace Loomora.WinUI.Prototype;

// The palette the person chose on the Spools page. Custom has no colours of its own: the spools are the palette.
internal enum PaletteKind
{
    Cmyk,
    Grayscale,
    Custom,
}

// One colour of a palette: a text name (never empty) and "#RRGGBB".
internal sealed record PaletteColour(string Name, string Hex);

internal static class PaletteMapper
{
    // A palette holds at most this many colours (the requirements, section 7.1).
    public const int MaxColours = 12;

    private static readonly PaletteColour[] CmykColours =
    {
        new PaletteColour("Cyan", "#00AEEF"),
        new PaletteColour("Magenta", "#EC008C"),
        new PaletteColour("Yellow", "#FFF200"),
        new PaletteColour("Black", "#231F20"),
    };

    private static readonly PaletteColour[] GrayscaleColours =
    {
        new PaletteColour("Black", "#000000"),
        new PaletteColour("Charcoal", "#36454F"),
        new PaletteColour("Light gray", "#D3D3D3"),
        new PaletteColour("White", "#FFFFFF"),
    };

    // The colours the palette brings; none for a custom palette.
    public static IReadOnlyList<PaletteColour> Colours(PaletteKind kind) =>
        kind == PaletteKind.Cmyk ? CmykColours : kind == PaletteKind.Grayscale ? GrayscaleColours : Array.Empty<PaletteColour>();

    // The colours of the palette that no spool has yet (compared by colour, not by name), in the palette order.
    public static IReadOnlyList<PaletteColour> Missing(PaletteKind kind, IEnumerable<string> spoolHexes)
    {
        HashSet<string> present = new HashSet<string>(spoolHexes.Select(Normalise), StringComparer.Ordinal);
        return Colours(kind).Where(colour => !present.Contains(Normalise(colour.Hex))).ToList();
    }

    // Why a colour cannot be kept, or null when it can: every colour keeps a text name.
    public static string? NameProblem(string name) =>
        string.IsNullOrWhiteSpace(name) ? "The colour has no name." : null;

    // Why `adding` more colours do not fit next to `existing` ones, or null when they do.
    public static string? CapacityProblem(int existing, int adding) =>
        existing + adding > MaxColours
            ? "A palette holds at most " + MaxColours + " colours."
            : null;

    private static string Normalise(string hex) => hex.Trim().ToUpperInvariant();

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
