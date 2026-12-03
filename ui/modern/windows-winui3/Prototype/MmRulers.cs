using System.Globalization;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The millimetre rulers of a drawing stage (the Composition tab and the support editor): a band on the top edge and one
// on the left edge, marked every 10 mm from the centre of the drawing (0 mm) with a label every 50 mm. The elements
// belong to the stage's XAML (one rectangle per band, one path for the ticks, one canvas for the labels); this class
// only fills them. Thread affinity: the UI thread.
internal sealed class MmRulers
{
    // The height of the top band and the width of the left band, in px: what a drawing keeps clear of.
    internal const double TopPx = 22;
    internal const double LeftPx = 40;

    // The marks are drawn while they are at least this far apart (a huge drawing would give a dense, useless ruler).
    private const double MinMarkSpacingPx = 2;

    private readonly Rectangle _top;
    private readonly Rectangle _left;
    private readonly Path _ticks;
    private readonly Canvas _labels;

    // The marks are rebuilt only when the stage's size or the scale changes (this key).
    private (double Width, double Height, double Scale) _key = (-1, -1, -1);

    internal MmRulers(Rectangle top, Rectangle left, Path ticks, Canvas labels)
    {
        _top = top;
        _left = left;
        _ticks = ticks;
        _labels = labels;
    }

    // Draws the rulers for a stage of `width` x `height` px whose 0 mm is at (centreX, centreY), at `mmScale` px per mm.
    // The y labels grow downwards, as the pixels do.
    internal void Render(double width, double height, double centreX, double centreY, double mmScale)
    {
        if ((width, height, mmScale) == _key)
            return;
        _key = (width, height, mmScale);
        _top.Width = width;
        _top.Height = TopPx;
        _left.Width = LeftPx;
        _left.Height = height;
        _labels.Children.Clear();
        var ticks = new GeometryGroup();
        if (10 * mmScale >= MinMarkSpacingPx)
        {
            // The visible marks, as multiples of 10 mm (k times 10 mm), from the first one at or after each edge of the stage.
            for (int k = (int)System.Math.Ceiling(-centreX / mmScale / 10); k * 10 * mmScale <= width - centreX; k++)
            {
                double x = centreX + k * 10 * mmScale;
                AddMark(ticks, k, new Point(x, TopPx - (k % 5 == 0 ? 10 : 5)), new Point(x, TopPx), x + 3, 3);
            }
            for (int k = (int)System.Math.Ceiling(-centreY / mmScale / 10); k * 10 * mmScale <= height - centreY; k++)
            {
                double y = centreY + k * 10 * mmScale;
                AddMark(ticks, k, new Point(LeftPx - (k % 5 == 0 ? 10 : 5), y), new Point(LeftPx, y), 3, y - 2);
            }
        }
        _ticks.Data = ticks;
    }

    // Adds one mark: its tick, and for a mark every 50 mm (k a multiple of 5) its label at (left, top).
    private void AddMark(GeometryGroup ticks, int k, Point from, Point to, double left, double top)
    {
        ticks.Children.Add(new LineGeometry { StartPoint = from, EndPoint = to });
        if (k % 5 != 0)
            return;
        var label = new TextBlock { Text = (k * 10).ToString(CultureInfo.InvariantCulture), FontSize = 12 };
        Canvas.SetLeft(label, left);
        Canvas.SetTop(label, top);
        _labels.Children.Add(label);
    }
}
