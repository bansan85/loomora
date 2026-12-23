using System.Globalization;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

// The millimetre rulers of a drawing stage (the Composition tab and the support editor): a band on the top edge and one
// on the left edge, marked from the centre of the drawing (0 mm) with a label every fifth mark. The step between two marks is
// 10 mm at the usual scale; a stage that zooms (StageView) gets a finer step when zoomed in and a coarser one when zoomed out,
// so that the marks are never closer than MinMarkSpacingPx. The elements belong to the stage's XAML (one rectangle per band,
// one path for the ticks, one canvas for the labels); this class only fills them. Thread affinity: the UI thread.
internal sealed class MmRulers
{
    // The height of the top band and the width of the left band, in px: what a drawing keeps clear of.
    internal const double TopPx = 22;
    internal const double LeftPx = 40;

    // The step between two marks is the smallest of 1, 2, 5, 10, 20, 50... (times a power of ten, in mm) that keeps the marks at
    // least this far apart (px). 16 px keeps the 10 mm step of a drawing of up to about 300 mm in a 500 px stage.
    private const double MinMarkSpacingPx = 16;

    private static readonly double[] StepMantissas = { 1, 2, 5 };

    private readonly Rectangle _top;
    private readonly Rectangle _left;
    private readonly Path _ticks;
    private readonly Canvas _labels;

    // The marks are rebuilt only when the stage's size, the position of 0 mm or the scale changes (this key).
    private (double Width, double Height, double CentreX, double CentreY, double Scale) _key = (-1, -1, 0, 0, -1);

    internal MmRulers(Rectangle top, Rectangle left, Path ticks, Canvas labels)
    {
        _top = top;
        _left = left;
        _ticks = ticks;
        _labels = labels;
    }

    // Draws the rulers for a stage of `width` x `height` px whose 0 mm is at (centreX, centreY), at `mmScale` px per mm (positive).
    // The y labels grow upwards: y is up in mm, as on the stage (StageMapping).
    internal void Render(double width, double height, double centreX, double centreY, double mmScale)
    {
        if ((width, height, centreX, centreY, mmScale) == _key)
            return;
        _key = (width, height, centreX, centreY, mmScale);
        _top.Width = width;
        _top.Height = TopPx;
        _left.Width = LeftPx;
        _left.Height = height;
        _labels.Children.Clear();
        var ticks = new GeometryGroup();
        if (!(mmScale > 0))
        {
            _ticks.Data = ticks;
            return;
        }
        double step = StepMm(mmScale);
        double stepPx = step * mmScale;
        // The visible marks, as multiples of the step (k times the step), from the first one at or after each edge of the stage.
        for (int k = (int)System.Math.Ceiling(-centreX / stepPx); k * stepPx <= width - centreX; k++)
        {
            double x = centreX + k * stepPx;
            AddMark(ticks, k, step, new Point(x, TopPx - (k % 5 == 0 ? 10 : 5)), new Point(x, TopPx), x + 3, 3);
        }
        for (int k = (int)System.Math.Ceiling((centreY - height) / stepPx); k * stepPx <= centreY; k++)
        {
            double y = StageMapping.PixelY(centreY, k * step, mmScale);
            AddMark(ticks, k, step, new Point(LeftPx - (k % 5 == 0 ? 10 : 5), y), new Point(LeftPx, y), 3, y - 2);
        }
        _ticks.Data = ticks;
    }

    // The step between two marks, in mm, at `mmScale` px per mm: 1, 2, 5, 10, 20, 50... down to 0.001 mm.
    private static double StepMm(double mmScale)
    {
        for (int power = -3; power < 9; power++)
        {
            foreach (double mantissa in StepMantissas)
            {
                double step = mantissa * System.Math.Pow(10, power);
                if (step * mmScale >= MinMarkSpacingPx)
                    return step;
            }
        }
        return 1e9;
    }

    // Adds one mark: its tick, and for every fifth mark (k a multiple of 5) its label, at (left, top). A mark is k times `stepMm`.
    private void AddMark(GeometryGroup ticks, int k, double stepMm, Point from, Point to, double left, double top)
    {
        ticks.Children.Add(new LineGeometry { StartPoint = from, EndPoint = to });
        if (k % 5 != 0)
            return;
        var label = new TextBlock { Text = (k * stepMm).ToString("0.###", CultureInfo.InvariantCulture), FontSize = 12 };
        Canvas.SetLeft(label, left);
        Canvas.SetTop(label, top);
        _labels.Children.Add(label);
    }
}
