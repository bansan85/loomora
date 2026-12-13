// The thumbnails of the Nails page that are drawn in code: the outline of a support in the look of the Supports page list, and the
// fit of an outline in a square, which the zone thumbnails use too (NailsPage.Zone.cs).
using System;
using System.Collections.Generic;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The space left around an outline in its thumbnail, in px, so that the line of the outline stays inside the square.
    private const double ThumbnailMargin = 2;

    // An outline scaled to fit a square of `side` px with `margin` px around it: the proportions are kept and the outline is centred
    // on both axes. The points are x, y pairs with y down. The caller gives at least one point.
    internal static List<Point> FitPoints(IReadOnlyList<(double X, double Y)> points, double side, double margin)
    {
        double minX = points.Min(point => point.X);
        double minY = points.Min(point => point.Y);
        double width = points.Max(point => point.X) - minX;
        double height = points.Max(point => point.Y) - minY;
        double scale = (side - 2 * margin) / Math.Max(Math.Max(width, height), 1e-9);
        double left = (side - width * scale) / 2;
        double top = (side - height * scale) / 2;
        return points.Select(point => new Point(left + (point.X - minX) * scale, top + (point.Y - minY) * scale)).ToList();
    }

    // The thumbnail of a support, as the Supports page lists it: the outline filled with the colour of the support, and the outline in
    // the accent colour (black or white where the accent does not read on the fill), at the thickness of the support outline.
    private static UIElement SupportThumbnail(FrameInfo support)
    {
        IReadOnlyList<(double X, double Y)> outline = CompositionStage.OutlineOf(support).Points;
        var canvas = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        if (outline.Count < 3)
            return canvas;
        SolidColorBrush fill = Swatch.Of(support.Background);
        var polygon = new Polygon
        {
            Stroke = SupportStore.OutlineBrush(fill.Color),
            StrokeThickness = DrawingStyle.SupportThickness,
            Fill = fill,
        };
        foreach (Point point in FitPoints(outline, ThumbnailSize, ThumbnailMargin))
            polygon.Points.Add(point);
        canvas.Children.Add(polygon);
        return canvas;
    }
}
