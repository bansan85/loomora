// The drawing of the composition stage that needs no control: the dim outside the crop.
// JobStage places the shapes on its canvas; nothing here reads the stage's state.
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StageGraphics
{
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
}
