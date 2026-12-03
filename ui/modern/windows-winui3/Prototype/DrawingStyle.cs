// The look of the drawings of the project, the same on the Supports, Nail layouts, Composition and Compute pages. Each item
// has one line style and one colour wherever it is drawn. The colours are a colour-blind-safe set (Okabe-Ito and Paul Tol),
// and each item differs from the others by its line style too (solid, dashed, dots), so the drawings stay readable without
// colour. The support takes the accent colour of the theme, the same brush in XAML (ThemeResource) and in code.
using Microsoft.UI.Xaml.Media;
using Windows.UI;

namespace Loomora.WinUI.Prototype;

internal static class DrawingStyle
{
    // The outline of a support: a solid line in the accent colour of the theme.
    internal const double SupportThickness = 2;

    // The shape of a nail layout (the area its nails may lie in): a dashed line.
    internal static readonly Color ShapeColor = Color.FromArgb(255, 0xD5, 0x5E, 0x00);
    internal const double ShapeThickness = 2;

    // The nails of a layout: filled dots.
    internal static readonly Color NailColor = Color.FromArgb(255, 0xCC, 0x79, 0xA7);

    // The outline of the picture of a composition, which is dragged to resize it: a solid line.
    internal static readonly Color PictureColor = Color.FromArgb(255, 0x00, 0x9E, 0x73);
    internal const double PictureThickness = 2;

    // A new dash array for each shape: a shape keeps its own collection.
    internal static DoubleCollection ShapeDashes() => new DoubleCollection { 4, 3 };

    // A new brush for each element that draws the colour.
    internal static SolidColorBrush Brush(Color color) => new SolidColorBrush(color);
}
