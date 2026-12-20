// The application mark: six nails on a circle, joined in order by six straight strings (a ring). Geometry from
// ui/assets/app-icon/mark.svg, scaled from its 256 px design. The string takes the accent colour and the nails the text
// colour, both from the theme. The string is at least 1 px so it stays visible at small sizes. Thread: the UI thread.
using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class MarkDrawing
{
    // Design units of mark.svg (256 px square): the nails sit 84 from the centre, a nail has a radius of 13, a string is 9 wide.
    private const int NailCount = 6;
    private const double DesignSize = 256;
    private const double RingRadius = 84;
    private const double NailRadius = 13;
    private const double StringWidth = 9;

    // Fills `canvas` with the mark, `size` px square, after clearing what it held.
    public static void Fill(Canvas canvas, double size)
    {
        canvas.Children.Clear();
        canvas.Width = size;
        canvas.Height = size;
        AutomationProperties.SetAccessibilityView(canvas, AccessibilityView.Raw);
        double scale = size / DesignSize;
        double centre = size / 2;
        double radius = RingRadius * scale;
        double nailRadius = NailRadius * scale;
        Brush stringBrush = (Brush)Application.Current.Resources["AccentFillColorDefaultBrush"];
        Brush nail = (Brush)Application.Current.Resources["TextFillColorPrimaryBrush"];

        Point[] nails = new Point[NailCount];
        for (int i = 0; i < NailCount; i++)
        {
            double angle = 2 * Math.PI * i / NailCount - Math.PI / 2;
            nails[i] = new Point(centre + radius * Math.Cos(angle), centre + radius * Math.Sin(angle));
        }
        for (int i = 0; i < NailCount; i++)
        {
            Point from = nails[i];
            Point to = nails[(i + 1) % NailCount];
            canvas.Children.Add(new Line
            {
                X1 = from.X, Y1 = from.Y, X2 = to.X, Y2 = to.Y,
                Stroke = stringBrush, StrokeThickness = Math.Max(1, StringWidth * scale),
            });
        }
        foreach (Point at in nails)
        {
            var dot = new Ellipse { Width = nailRadius * 2, Height = nailRadius * 2, Fill = nail };
            Canvas.SetLeft(dot, at.X - nailRadius);
            Canvas.SetTop(dot, at.Y - nailRadius);
            canvas.Children.Add(dot);
        }
    }
}
