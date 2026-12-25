// The look of the drawings of the project, the same on the Supports, Nail layouts, Composition and Compute pages. Each item
// has one line style and one colour wherever it is drawn. The colours are a colour-blind-safe set (Okabe-Ito and Paul Tol),
// and each item differs from the others by its line style too (solid, dashed, dots), so the drawings stay readable without
// colour. The outline of a support is set once, below, and every drawing of a support takes it.
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using Windows.UI;

namespace Loomora.WinUI.Prototype;

internal static class DrawingStyle
{
    // The one definition of the outline of a support, wherever a support is drawn (the Supports list and editor, the Nails and
    // Compute stages, the thumbnails and the placement icons). The line is solid and SupportThickness wide. Its brush is
    // SupportOutlineBrush of the colour of the support, or SupportOutlineDefault when no colour is known.
    internal const double SupportThickness = 2;

    // The outline of a support with no known fill (a job's crop frame, a placement icon, a stage before its colour is set): the
    // accent brush of the theme. shortcut: the brush is the one of the theme at the call, so an outline already drawn keeps the
    // accent of the old theme until it is set again, upgrade with a theme-changed handler on each drawing.
    internal static Microsoft.UI.Xaml.Media.Brush SupportOutlineDefault =>
        (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["AccentFillColorDefaultBrush"];

    // The outline of a support filled with `fill`: the accent brush when it reads on the fill (SupportStore.OutlineColour), else
    // black or white, whichever contrasts more.
    internal static Microsoft.UI.Xaml.Media.Brush SupportOutlineBrush(Color fill)
    {
        Microsoft.UI.Xaml.Media.Brush accent = SupportOutlineDefault;
        if (accent is not SolidColorBrush solid)
            return new SolidColorBrush(SupportStore.Contrasting(fill));
        Color line = SupportStore.OutlineColour(fill, solid.Color);
        bool accentLine = line.R == solid.Color.R && line.G == solid.Color.G && line.B == solid.Color.B;
        return accentLine ? accent : new SolidColorBrush(line);
    }

    // The nailing area of a fixed nail set (the area its nails may lie in): a dashed line in the one nailing area colour of the
    // app. The thumbnails of the Nailing area dropdown take this colour too.
    internal static readonly Color NailingAreaColor = Color.FromArgb(255, 0xD5, 0x5E, 0x00);
    internal const double NailingAreaThickness = 2;

    // The box of a nailing area that is dragged to move and resize it, with its handles: a thin solid line in the nailing area colour,
    // so the dashed outline of the area stays readable inside it.
    internal const double NailingAreaBoxThickness = 1;

    // The zone where no nail fits (the part of the nailing area closer than the minimum distance to the support outline): red and
    // semi-transparent, drawn over the nailing area, with no line.
    internal static readonly Color NoNailZoneColor = Color.FromArgb(0x80, 0xFF, 0x00, 0x00);

    // The nails of every drawing (the stages of the Supports and Images tabs, the fill icons): filled dots, in this one colour.
    internal static readonly Color NailColor = Color.FromArgb(255, 0xCC, 0x79, 0xA7);

    // The outline of the image of a composition, which is dragged to resize it: a solid line, with its handles. It is the Okabe-Ito
    // orange: on the blue-orange axis, which stays distinct for the common colour blindnesses, so it cannot be taken for the support
    // outline whatever the accent colour of the theme is (blue by default, but also teal or green, which a bluish green
    // is too close to). It reads on the light and on the dark stage, and it is a lighter, yellower orange than the vermillion of
    // the nailing area, which is dashed. Every tab that draws the image outline takes this one colour.
    internal static readonly Color ImageColor = Color.FromArgb(255, 0xE6, 0x9F, 0x00);
    internal const double ImageThickness = 2;

    // A new dash array for each nailing area drawing: a drawing keeps its own collection.
    internal static DoubleCollection NailingAreaDashes() => new DoubleCollection { 4, 3 };

    // A new brush for each element that draws the colour.
    internal static SolidColorBrush Brush(Color color) => new SolidColorBrush(color);
}
