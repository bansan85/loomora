// The strings of a computed path on the stage (the Compute path preview): one segment per pair of consecutive nails the path visits,
// in the order of its steps. JobStage.xaml.cs draws the support, the nails and the picture; this part adds the strings above the
// nails, in the same frame: mm from the centre of the support, moved by the layout offset, as the nails are (ApplyLayoutOffset).
// The strings take the colour of the job's spool, drawn with the job's transparency (else the spool's opacity), and the layer shows
// the first lines of the path. Each segment is its own element, so the strokes of overlapping segments add up as the layers of the
// core's preview do: with a stroke opacity a, k overlapping strings let through (1 - a) to the power k.
using System;
using System.Collections.Generic;
using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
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

    // The container of the strings (the path strings of the view) and its segments: one Line each, in the container.
    private Canvas? _strings;
    private readonly List<Line> _segments = new List<Line>();
    // The stroke of the segments: the spool's colour, with the opacity of the job. It is made again for each new path.
    private SolidColorBrush? _stroke;
    private PathView? _path;
    // The number of lines the strings show, from the first one (the layer); null shows all of them.
    private int? _lines;
    // The placement the segments were last laid out for: the path, the layout offset, and the scale and the centre of the stage.
    private (PathView Path, double OffsetX, double OffsetY, double Scale, double CentreX, double CentreY)? _laidOut;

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

    // Shows the first lines of the path (the layer): the strings up to the nail at that line. Null shows the whole path. A line
    // beyond the path shows all of it; 0 shows none.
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
        _strings = new Canvas { IsHitTestVisible = false };
        AutomationProperties.SetName(_strings, "Path strings");
        Stage.Children.Insert(Stage.Children.IndexOf(NailsPath), _strings);
    }

    // Draws the strings: the segments of the path are laid out when the path or the placement changed, and the layer only
    // shows the first ones. With no path the segments are removed.
    private void RenderStrings()
    {
        if (_strings == null)
            return;
        if (_path == null)
        {
            _strings.Children.Clear();
            _segments.Clear();
            _laidOut = null;
            _stroke = null;
            _strings.Visibility = Visibility.Collapsed;
            return;
        }
        // One segment per pair of consecutive nails; the lines shown are the first ones, within the path.
        int total = _path.Nails.Count - 1;
        int shown = _lines is int layer ? Math.Clamp(layer, 0, total) : total;
        (Color colour, double opacity, string hex) = StringLook(_path);
        AutomationProperties.SetName(_strings, "Path strings, spool colour " + hex + ", opacity "
            + opacity.ToString("0.##", CultureInfo.InvariantCulture) + ", lines shown " + shown);
        if (ViewIdPrefix.Length > 0)
            AutomationProperties.SetAutomationId(_strings, ViewIdPrefix + ".path-strings");
        LaySegments(colour, opacity, total);
        for (int i = 0; i < _segments.Count; i++)
            _segments[i].Visibility = i < shown ? Visibility.Visible : Visibility.Collapsed;
        // The strings are drawn on the Compute path only (the layout mode), and when a line is shown.
        _strings.Visibility = _layoutMode && shown > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // Lays the segments out on the stage: one Line per segment, from a nail to the next one, moved by the layout offset as the nails
    // are. The lines are kept while the path and the placement do not change, so a drag or a change of the layer does not lay them out again.
    private void LaySegments(Color colour, double opacity, int total)
    {
        if (_strings == null || _path == null)
            return;
        (double offsetX, double offsetY) = LayoutOffsetMm;
        if (_laidOut is { } laid && ReferenceEquals(laid.Path, _path) && laid.OffsetX == offsetX && laid.OffsetY == offsetY
            && laid.Scale == MmScale && laid.CentreX == CentreX && laid.CentreY == CentreY)
            return;
        if (_laidOut is not { } previous || !ReferenceEquals(previous.Path, _path))
            _stroke = new SolidColorBrush(colour) { Opacity = opacity };
        // The segments: the missing ones are added to the container, the extra ones are removed.
        while (_segments.Count < total)
        {
            var line = new Line { StrokeThickness = StringThickness, IsHitTestVisible = false };
            _segments.Add(line);
            _strings.Children.Add(line);
        }
        while (_segments.Count > total)
        {
            _strings.Children.Remove(_segments[_segments.Count - 1]);
            _segments.RemoveAt(_segments.Count - 1);
        }
        IReadOnlyList<(double X, double Y)> nails = _path.Nails;
        var from = ToStage(nails[0].X + offsetX, nails[0].Y + offsetY);
        for (int i = 0; i < total; i++)
        {
            var to = ToStage(nails[i + 1].X + offsetX, nails[i + 1].Y + offsetY);
            Line line = _segments[i];
            line.X1 = from.X;
            line.Y1 = from.Y;
            line.X2 = to.X;
            line.Y2 = to.Y;
            line.Stroke = _stroke;
            from = to;
        }
        _laidOut = (_path, offsetX, offsetY, MmScale, CentreX, CentreY);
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
