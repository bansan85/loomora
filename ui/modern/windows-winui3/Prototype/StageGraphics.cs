// The drawing of the composition stage that needs no control: the colour of the board and the dim outside the crop.
// JobStage places the shapes on its canvas; nothing here reads the stage's state.
using System.Globalization;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;
using Windows.UI;

namespace Loomora.WinUI.Prototype;

internal static class StageGraphics
{
    // The neutral board of a support without a colour (the colour tokens of the spec).
    private const string NeutralBoard = "#D9D4C7";

    // The brush of the board: the support's colour as "#RRGGBB", or the neutral board when the support has none or the value
    // is not that form.
    public static SolidColorBrush BoardBrush(string? hex)
    {
        if (!TryParseHex(hex, out Color colour))
            TryParseHex(NeutralBoard, out colour);
        return new SolidColorBrush(colour);
    }

    // The geometry that dims the stage outside the crop: the whole stage with the crop cut out (an ellipse for a circular
    // fit, a rectangle otherwise). The crop is in the stage's pixels.
    public static Geometry DimOutside(double width, double height, Rect crop, bool circular)
    {
        Geometry hole = circular
            ? new EllipseGeometry
            {
                Center = new Point(crop.X + crop.Width / 2, crop.Y + crop.Height / 2),
                RadiusX = crop.Width / 2,
                RadiusY = crop.Height / 2,
            }
            : new RectangleGeometry { Rect = crop };
        var group = new GeometryGroup { FillRule = FillRule.EvenOdd };
        group.Children.Add(new RectangleGeometry { Rect = new Rect(0, 0, width, height) });
        group.Children.Add(hole);
        return group;
    }

    private static bool TryParseHex(string? hex, out Color colour)
    {
        colour = default;
        if (hex == null || hex.Length != 7 || hex[0] != '#'
            || !int.TryParse(hex.Substring(1), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out int value))
            return false;
        colour = Color.FromArgb(255, (byte)(value >> 16), (byte)(value >> 8), (byte)value);
        return true;
    }
}
