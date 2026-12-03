// The strings of a computed path on the stage (the Compute path preview): one polyline through the nails the path visits, in the
// order of its steps. JobStage.xaml.cs draws the support, the nails and the picture; this part adds the strings above the nails,
// in the same frame: mm from the centre of the support, moved by the layout offset, as the nails are (ApplyLayoutOffset).
// The strings take the colour of the job's spool, drawn with the job's transparency (else the spool's opacity), and the layer
// shows the first lines of the path. The strokes of one path do not add up where they overlap, unlike the layers of the core's
// preview: the opacity is an approximation of it.
using System;
using System.Collections.Generic;
using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.UI;

namespace Loomora.WinUI.Prototype;

// What the stage draws of a computed path: its nails in the order of its steps (mm from the centre of the support), the colour
// and the opacity of its spool (a null colour is the fallback red), the job's transparency (null: the spool's opacity), the
// string diameter in mm and the resolution level (ImageEditPipeline.Resolution*), and the canvas of the job in pixels when the
// job has one (null: the canvas is computed from the frame).
internal sealed record PathView(
    IReadOnlyList<(double X, double Y)> Nails,
    string? SpoolColour,
    double? SpoolOpacity,
    double? Transparency,
    double DiameterMm,
    int Level,
    (uint Width, uint Height)? Canvas);

public sealed partial class JobStage
{
    // The colour of the strings when the spool is unknown: the fixed thread colour of NailPicture.xaml.
    private const string FallbackStringHex = "#C42B1C";
    private static readonly Color FallbackStringColor = Color.FromArgb(255, 0xC4, 0x2B, 0x1C);
    private const double StringThickness = 1.5;

    private Path? _strings;
    private PathView? _path;
    // The number of lines the strings show, from the first one (the layer); null shows all of them.
    private int? _lines;

    // Shows the path of the job on the stage, or removes it (null). A path with fewer than two nails draws no string.
    internal void SetPath(PathView? path)
    {
        EnsureStrings();
        _path = path is { Nails.Count: >= 2 } ? path : null;
        if (_path == null)
            _detailOn = false;
        // The high-resolution view follows the job: it is rebuilt for the new path (see RefreshDetail).
        if (_detailOn)
            RefreshDetail();
        Render();
        // Render draws the strings in the layout mode only; their own drawing is also made here, so that a removed path clears them.
        RenderStrings();
    }

    // Shows the first lines of the path (the layer): the strings up to the nail at that line. Null shows the whole path.
    internal void SetStringLines(int? lines)
    {
        _lines = lines;
        RenderStrings();
    }

    // The path as points only, with no spool: the fallback colour and full opacity. For a caller that has no job.
    internal void SetStringPoints(IReadOnlyList<(double X, double Y)>? points) =>
        SetPath(points == null
            ? null
            : new PathView(points, null, null, null, 0, ImageEditPipeline.ResolutionStandard, null));

    private void EnsureStrings()
    {
        if (_strings != null)
            return;
        _strings = new Path
        {
            StrokeThickness = StringThickness,
            IsHitTestVisible = false,
        };
        AutomationProperties.SetName(_strings, "Path strings");
        Stage.Children.Insert(Stage.Children.IndexOf(NailsPath), _strings);
    }

    private void RenderStrings()
    {
        if (_strings == null)
            return;
        // The lines shown: the layer, within the lines of the path.
        int total = _path == null ? 0 : _path.Nails.Count - 1;
        int shown = _lines is int layer ? Math.Clamp(layer, 0, total) : total;
        if (_path != null)
        {
            (Color colour, double opacity, string hex) = StringLook(_path);
            _strings.Stroke = new SolidColorBrush(colour) { Opacity = opacity };
            AutomationProperties.SetName(_strings, "Path strings, spool colour " + hex + ", opacity "
                + opacity.ToString("0.##", CultureInfo.InvariantCulture) + ", lines shown " + shown);
            if (ViewIdPrefix.Length > 0)
                AutomationProperties.SetAutomationId(_strings, ViewIdPrefix + ".path-strings");
        }
        // The strings are drawn on the Compute path only (the layout mode), and when a line is shown.
        if (!_layoutMode || _path == null || shown < 1)
        {
            _strings.Data = null;
            _strings.Visibility = Visibility.Collapsed;
            return;
        }
        IReadOnlyList<(double X, double Y)> nails = _path.Nails;
        (double offsetX, double offsetY) = LayoutOffsetMm;
        var figure = new PathFigure
        {
            StartPoint = ToStage(nails[0].X + offsetX, nails[0].Y + offsetY),
            IsClosed = false,
            IsFilled = false,
        };
        var segment = new PolyLineSegment();
        for (int i = 1; i <= shown; i++)
            segment.Points.Add(ToStage(nails[i].X + offsetX, nails[i].Y + offsetY));
        figure.Segments.Add(segment);
        _strings.Data = new PathGeometry { Figures = new PathFigureCollection { figure } };
        _strings.Visibility = Visibility.Visible;
    }

    // The colour, the opacity and the text of the colour of the strings: the spool's colour (the fallback red when it is not
    // known), and the opacity of the job's transparency, else the spool's, else opaque, clamped to 0 to 1.
    private static (Color Colour, double Opacity, string Hex) StringLook(PathView path)
    {
        Color? colour = ColourOf(path.SpoolColour);
        double? opacity = path.Transparency ?? path.SpoolOpacity;
        double alpha = opacity is { } value && double.IsFinite(value) ? Math.Clamp(value, 0, 1) : 1;
        if (colour is { } known)
            return (known, alpha, path.SpoolColour!);
        return (FallbackStringColor, alpha, FallbackStringHex);
    }

    // A colour written "#rrggbb" (the hex digits of either case), or null when the text is not one.
    internal static Color? ColourOf(string? hex)
    {
        if (hex is not { Length: 7 } || hex[0] != '#')
            return null;
        for (int i = 1; i < hex.Length; i++)
        {
            if (!Uri.IsHexDigit(hex[i]))
                return null;
        }
        byte red = Convert.ToByte(hex.Substring(1, 2), 16);
        byte green = Convert.ToByte(hex.Substring(3, 2), 16);
        byte blue = Convert.ToByte(hex.Substring(5, 2), 16);
        return Color.FromArgb(255, red, green, blue);
    }
}
