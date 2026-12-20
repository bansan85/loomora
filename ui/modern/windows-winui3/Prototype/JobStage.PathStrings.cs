// The strings of a computed path on the stage (the Compute path preview): the segments the core computes, one per string, in the
// order of its steps. JobStage.xaml.cs draws the support, the nails and the picture; this part adds the strings above the nails.
// The strings are in the same frame as the nails: mm from the centre of the support, with the layout offset already in them (the
// core's job works on the moved nails), so the offset is not applied again. The strings take the colour of the job's spool, drawn
// with the spool's opacity, and the layer shows
// the first lines of the path. Each segment is its own element, so the strokes of overlapping segments add up as the layers of the
// core's preview do: with a stroke opacity a, k overlapping strings let through (1 - a) to the power k. Zoomed out, a stage pixel
// stacks more strings than a canvas pixel, so the stroke opacity is reduced with the view (ReducedOpacity).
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

// What the stage draws of a computed path: its strings in the order of its steps (mm from the centre of the support, the layout
// offset included), the colour and the opacity of its spool (a null colour is the fallback red), the string diameter in mm, the
// resolution level (ImageEditPipeline.Resolution*), and the canvas of the job in pixels when the job has one (null: computed from
// the frame).
internal sealed record PathView(
    IReadOnlyList<(double Ax, double Ay, double Bx, double By)> Strings,
    string? SpoolColour,
    double? SpoolOpacity,
    double DiameterMm,
    int Level,
    (uint Width, uint Height)? Canvas);

public sealed partial class JobStage
{
    // The colour of the strings when the spool is unknown: the fixed string colour of NailPicture.xaml.
    private const string FallbackStringHex = "#C42B1C";
    private static readonly Color FallbackStringColor = Color.FromArgb(255, 0xC4, 0x2B, 0x1C);
    private const double StringThickness = 1.5;

    // The container of the strings (the path strings of the view) and its segments: one Line each, in the container.
    private Canvas? _strings;
    private readonly List<Line> _segments = new List<Line>();
    // The stroke of the segments: the spool's colour, with the opacity of the spool. It is made again for each new path.
    private SolidColorBrush? _stroke;
    private PathView? _path;

    // True on the Compute path with a path shown (SetPath): the normal view is the result, the support fill with the strings over it,
    // and the picture is not drawn. Without a path (the Composition tab, the nails preview) it is drawn.
    private bool ResultShown => _layoutMode && _path != null;

    // The number of lines the strings show, from the first one (the layer); null shows all of them.
    private int? _lines;
    // The placement the segments were last laid out for: the path, and the scale and the centre of the stage.
    private (PathView Path, double Scale, double CentreX, double CentreY)? _laidOut;

    // Shows the path of the job on the stage, or removes it (null). A path with no string draws none.
    internal void SetPath(PathView? path)
    {
        EnsureStrings();
        _path = DrawsAnyString(path) ? path : null;
        Render();
        // Render draws the strings in the layout mode only; their own drawing is also made here, so that a removed path clears them.
        RenderStrings();
    }

    // True when the path has a string to draw.
    internal static bool DrawsAnyString(PathView? path) => path is { Strings.Count: > 0 };

    // Shows the first lines of the path (the layer): the strings up to that line. Null shows the whole path. A line
    // beyond the path shows all of it; 0 shows none.
    internal void SetStringLines(int? lines)
    {
        _lines = lines;
        RenderStrings();
    }

    private void EnsureStrings()
    {
        if (_strings != null)
            return;
        _strings = new Canvas { IsHitTestVisible = false };
        AutomationProperties.SetName(_strings, "Path strings");
        Stage.Children.Insert(Stage.Children.IndexOf(NailsPath), _strings);
    }

    // The number of lines shown of a path of `total` lines: the first ones, as the layer says (null shows all of them). A layer
    // beyond the path shows all of it, and a negative one shows none.
    internal static int LinesShown(int? lines, int total) => lines is int layer ? Math.Clamp(layer, 0, total) : total;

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
        // One Line per string of the path.
        int total = _path.Strings.Count;
        int shown = LinesShown(_lines, total);
        (Color colour, double opacity, string hex) = StringLook(_path);
        AutomationProperties.SetName(_strings, "Path strings, spool colour " + hex + ", opacity "
            + opacity.ToString("0.##", CultureInfo.InvariantCulture) + ", lines shown " + shown);
        if (ViewIdPrefix.Length > 0)
            AutomationProperties.SetAutomationId(_strings, ViewIdPrefix + ".path-strings");
        LaySegments(colour, opacity, total);
        for (int i = 0; i < _segments.Count; i++)
            _segments[i].Visibility = i < shown ? Visibility.Visible : Visibility.Collapsed;
        // The strings are drawn on the Compute path only (the layout mode). The container stays visible with no line shown (every
        // segment is collapsed), so that its name still says "lines shown 0" to a UI Automation client.
        _strings.Visibility = _layoutMode ? Visibility.Visible : Visibility.Collapsed;
    }

    // The opacity of a string at the current view (ReducedOpacity): the job's canvas over the stage, in pixels per millimetre.
    private double ViewOpacity(double opacity) => ReducedOpacity(opacity, CanvasPixelsPerMm(), MmScale);

    // The canvas of the job in pixels per millimetre: the pixels per string of its resolution level over the string's diameter.
    // Zero without a path or a diameter, which leaves the opacity unchanged.
    private double CanvasPixelsPerMm() =>
        _path is { DiameterMm: > 0 } path ? PixelsPerString(path.Level) / path.DiameterMm : 0;

    // The canvas pixels per string diameter of each resolution level (core/src/path/canvas.hpp): standard 1, high quality 2, low memory 0.5.
    private static double PixelsPerString(int level) => level switch
    {
        1 => 2.0,
        2 => 0.5,
        _ => 1.0,
    };

    // The opacity of a string drawn on a stage where a pixel is `canvasPixelsPerMm / stagePixelsPerMm` canvas pixels across (the ratio).
    // Each canvas pixel is one layer of string: a stage pixel crossed by strings stacks about `ratio` times more of them, so each layer
    // is lowered to keep the transmittance of the canvas, (1 - a) ^ ratio = 1 - a'. A ratio of one or less, or an unknown scale, keeps the opacity.
    internal static double ReducedOpacity(double opacity, double canvasPixelsPerMm, double stagePixelsPerMm)
    {
        if (!(canvasPixelsPerMm > 0) || !(stagePixelsPerMm > 0))
            return opacity;
        double ratio = canvasPixelsPerMm / stagePixelsPerMm;
        return ratio <= 1 ? opacity : 1 - Math.Pow(1 - opacity, 1 / ratio);
    }

    // Lays the strings out on the stage: one Line per string, from its start to its end. The lines are kept while the path and
    // the placement do not change, so a drag or a change of the layer does not lay them out again.
    private void LaySegments(Color colour, double opacity, int total)
    {
        if (_strings == null || _path == null)
            return;
        if (_laidOut is { } laid && ReferenceEquals(laid.Path, _path) && laid.Scale == MmScale
            && laid.CentreX == CentreX && laid.CentreY == CentreY)
            return;
        if (_laidOut is not { } previous || !ReferenceEquals(previous.Path, _path) || _stroke == null)
            _stroke = new SolidColorBrush(colour);
        // The opacity depends on the view as well as on the path: a zoom out stacks more strings on each stage pixel.
        _stroke.Opacity = ViewOpacity(opacity);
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
        for (int i = 0; i < total; i++)
        {
            (double ax, double ay, double bx, double by) = _path.Strings[i];
            var from = ToStage(ax, ay);
            var to = ToStage(bx, by);
            Line line = _segments[i];
            line.X1 = from.X;
            line.Y1 = from.Y;
            line.X2 = to.X;
            line.Y2 = to.Y;
            line.Stroke = _stroke;
        }
        _laidOut = (_path, MmScale, CentreX, CentreY);
    }

    // The colour, the opacity and the text of the colour of the strings: the spool's colour (the fallback red when it is not
    // known), and the spool's opacity, else opaque, clamped to 0 to 1.
    private static (Color Colour, double Opacity, string Hex) StringLook(PathView path)
    {
        Color? colour = ColourOf(path.SpoolColour);
        double alpha = path.SpoolOpacity is { } value && double.IsFinite(value) ? Math.Clamp(value, 0, 1) : 1;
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
