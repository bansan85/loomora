// The strings of a computed path on the stage (the Compute path preview): one polyline through the nails the path visits, in the
// order of its steps. JobStage.xaml.cs draws the support, the nails and the picture; this part adds the strings above the nails,
// in the same frame: mm from the centre of the support, moved by the layout offset, as the nails are (ApplyLayoutOffset).
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.UI;

namespace Loomora.WinUI.Prototype;

public sealed partial class JobStage
{
    // The colour the backend's threads are drawn with (NailPicture.xaml), so that a path reads the same on every picture.
    private static readonly Color StringColor = Color.FromArgb(255, 0xC4, 0x2B, 0x1C);
    private const double StringThickness = 1.5;

    private Path? _strings;
    private IReadOnlyList<(double X, double Y)>? _stringPoints;

    // The path through the nails, in mm from the centre of the support (before the layout offset); null draws none, and fewer
    // than two points draw none. Only the layout mode of the stage shows them.
    internal void SetStringPoints(IReadOnlyList<(double X, double Y)>? points)
    {
        if (_strings == null)
        {
            _strings = new Path
            {
                Stroke = new SolidColorBrush(StringColor),
                StrokeThickness = StringThickness,
                IsHitTestVisible = false,
            };
            AutomationProperties.SetName(_strings, "Path strings");
            Stage.Children.Insert(Stage.Children.IndexOf(NailsPath), _strings);
            Stage.SizeChanged += (sender, e) => RenderStrings();
        }
        _stringPoints = points;
        RenderStrings();
    }

    private void RenderStrings()
    {
        if (_strings == null)
            return;
        if (!_layoutMode || _stringPoints is not { Count: >= 2 } points)
        {
            _strings.Data = null;
            _strings.Visibility = Visibility.Collapsed;
            return;
        }
        (double offsetX, double offsetY) = LayoutOffsetMm;
        var figure = new PathFigure
        {
            StartPoint = ToStage(points[0].X + offsetX, points[0].Y + offsetY),
            IsClosed = false,
            IsFilled = false,
        };
        var segment = new PolyLineSegment();
        for (int i = 1; i < points.Count; i++)
            segment.Points.Add(ToStage(points[i].X + offsetX, points[i].Y + offsetY));
        figure.Segments.Add(segment);
        _strings.Data = new PathGeometry { Figures = new PathFigureCollection { figure } };
        _strings.Visibility = Visibility.Visible;
    }
}
