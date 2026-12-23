// The thumbnails drawn in code: the outline of a support in the look of the Supports page list, and the fit of an outline in a
// square, which the fixed nail set thumbnails use too.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;
using Windows.Storage.Streams;

namespace Loomora.WinUI.Prototype;

internal static class ShapeThumbnails
{
    // The side of a thumbnail of a fixed nail set or a shape, in px.
    private const double ThumbnailSize = 40;
    // The space left around an outline in its thumbnail, in px, so that the line of the outline stays inside the square.
    private const double ThumbnailMargin = 2;

    // An outline scaled to fit a square of `side` px with `margin` px around it: the proportions are kept and the outline is centred
    // on both axes. The points are x, y pairs with y up, so the greatest y is drawn at the top. The caller gives at least one point.
    internal static List<Point> FitPoints(IReadOnlyList<(double X, double Y)> points, double side, double margin)
    {
        double minX = points.Min(point => point.X);
        double minY = points.Min(point => point.Y);
        double maxY = points.Max(point => point.Y);
        double width = points.Max(point => point.X) - minX;
        double height = maxY - minY;
        double scale = (side - 2 * margin) / Math.Max(Math.Max(width, height), 1e-9);
        double left = (side - width * scale) / 2;
        double top = (side - height * scale) / 2;
        return points.Select(point => new Point(left + (point.X - minX) * scale, top + (maxY - point.Y) * scale)).ToList();
    }

    // The bitmap of a thumbnail PNG, decoded before it is handed to a control. A PNG the decoder refuses gives null: a thumbnail is
    // optional, so the control keeps its frame and the row keeps its name and its type.
    internal static async Task<BitmapImage?> DecodeThumbnailAsync(byte[] png)
    {
        try
        {
            using var stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(png.AsBuffer());
            stream.Seek(0);
            var bitmap = new BitmapImage();
            await bitmap.SetSourceAsync(stream);
            return bitmap;
        }
        catch (COMException)
        {
            return null;
        }
    }

    // Gives a decoded bitmap to a control once it is decoded. Nothing is given when the decode failed.
    internal static async Task WhenDecodedAsync(Task<BitmapImage?> decoded, Action<Microsoft.UI.Xaml.Media.ImageSource> show)
    {
        BitmapImage? bitmap = await decoded;
        if (bitmap != null)
            show(bitmap);
    }

    // The thumbnail of a support, as the Supports page lists it: the outline filled with the colour of the support, and the outline in
    // the accent colour (black or white where the accent does not read on the fill), at the thickness of the support outline.
    internal static UIElement SupportThumbnail(FrameInfo support)
    {
        IReadOnlyList<(double X, double Y)> outline = StringStage.OutlineOf(support).Points;
        var canvas = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        if (outline.Count < 3)
            return canvas;
        SolidColorBrush fill = Swatch.Of(support.Background);
        var polygon = new Polygon
        {
            Stroke = DrawingStyle.SupportOutlineBrush(fill.Color),
            StrokeThickness = DrawingStyle.SupportThickness,
            Fill = fill,
        };
        foreach (Point point in FitPoints(outline, ThumbnailSize, ThumbnailMargin))
            polygon.Points.Add(point);
        canvas.Children.Add(polygon);
        return canvas;
    }
}
