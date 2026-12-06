// The string-art drawing of the mark and of the Home page: nails on a circle and the chords of a cardioid (the thread goes
// from each nail to the one at twice its number). Drawn in code with theme brushes, so it follows the theme and the
// high-contrast themes. Some chords take the accent colour. Thread: the UI thread.
using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype;

internal static class StringArtDrawing
{
    // Fills `canvas` (a square of `size` px) with `nails` nails. `accentEvery` is the step of the chords drawn in the accent
    // colour (0: none).
    public static void Fill(Canvas canvas, double size, int nails, double nailRadius, double thickness, int accentEvery)
    {
        canvas.Children.Clear();
        canvas.Width = size;
        canvas.Height = size;
        AutomationProperties.SetAccessibilityView(canvas, AccessibilityView.Raw);
        double centre = size / 2;
        double radius = centre - nailRadius - 0.5;
        Brush thread = (Brush)Application.Current.Resources["TextFillColorTertiaryBrush"];
        Brush accent = (Brush)Application.Current.Resources["AccentFillColorDefaultBrush"];
        Brush nail = (Brush)Application.Current.Resources["TextFillColorSecondaryBrush"];

        for (int i = 0; i < nails; i++)
        {
            int target = 2 * i % nails;
            if (target == i)
                continue;
            bool highlighted = accentEvery > 0 && i % accentEvery == 0;
            Point from = NailPoint(i, nails, centre, radius);
            Point to = NailPoint(target, nails, centre, radius);
            canvas.Children.Add(new Line
            {
                X1 = from.X, Y1 = from.Y, X2 = to.X, Y2 = to.Y,
                Stroke = highlighted ? accent : thread,
                StrokeThickness = highlighted ? thickness * 1.8 : thickness,
            });
        }
        for (int i = 0; i < nails; i++)
        {
            Point at = NailPoint(i, nails, centre, radius);
            Ellipse dot = new Ellipse { Width = nailRadius * 2, Height = nailRadius * 2, Fill = nail };
            Canvas.SetLeft(dot, at.X - nailRadius);
            Canvas.SetTop(dot, at.Y - nailRadius);
            canvas.Children.Add(dot);
        }
    }

    private static Point NailPoint(int index, int nails, double centre, double radius)
    {
        double angle = 2 * Math.PI * index / nails - Math.PI / 2;
        return new Point(centre + radius * Math.Cos(angle), centre + radius * Math.Sin(angle));
    }
}
