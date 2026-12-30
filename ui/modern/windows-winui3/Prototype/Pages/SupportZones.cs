// The supports of the supports page, read from the frames of the session, with their exclusion zones.
// A support is a frame of the project: its shape (the parameters the shape module takes) and its zones. An
// exclusion zone of the file format is a shape placed at a position in mm from the centre of the frame, not a
// reference to another support: a zone takes the shape of a support when it is bound to it, and keeps it alone.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// A support: its identifier in the project (0 for one that is not stored yet), its name, its kind (2D, or 3D
// planned: kept unchanged and listed read-only), its shape, the polyline of a free silhouette (null for the other
// shapes), its exclusion zones, the JSON the frame was read from (so that a change of the name alone keeps every
// other member), its background, the resolved outline as stored (flat x, y pairs in mm, for the list thumbnail) and its nail
// sets (NailSets).
internal sealed record SupportItem(uint Id, string Name, bool Is3D, ShapeSpec Spec, double[]? Polyline,
    IReadOnlyList<ZoneItem> Zones, string Json, string Background, double[] StoredOutline)
{
    // The side (px) of the thumbnail of a support in the list, and the radius (px) of the dot of a nail drawn in it.
    internal const double ThumbnailSide = 48;
    internal const double NailDotRadius = 1.5;

    // The label a 3D frame carries in the list; a 2D row shows its name only.
    public string Summary => Is3D ? "3D, planned" : string.Empty;

    public Visibility SummaryVisibility => Is3D ? Visibility.Visible : Visibility.Collapsed;

    // The name a screen reader reads for the row.
    public string RowName => Is3D ? (Name.Length > 0 ? Name + ", " : string.Empty) + "3D, planned" : Name;

    // The text assistive technology and the UI tests read for a row of the list (the item is not a control).
    public override string ToString() => RowName;

    // Outline for the list thumbnail (48 px), from the stored polyline. A 3D frame has no preview.
    public PointCollection? Outline => Is3D ? null : SupportPoints.Fit(StoredOutline, ThumbnailSide);

    // The thumbnail fills the outline with the colour of the support, and strokes it with the support outline of DrawingStyle, as the
    // thumbnails and the stages of the other pages do (its brush for this fill, and its thickness).
    public Brush OutlineFill => Swatch.Of(Background);

    public Brush OutlineStroke => DrawingStyle.SupportOutlineBrush(Swatch.Of(Background).Color);

    public double OutlineThickness => DrawingStyle.SupportThickness;

    // The nail sets of the support, counted when the list is filled. A 3D support has none.
    public SupportNailSets NailSets { get; init; } = new SupportNailSets(0);

    // The dots of the nails show for one set: the dots are drawn once the nails of the set are read.
    public Visibility DotsVisibility => NailSets.Count == 1 ? Visibility.Visible : Visibility.Collapsed;

    // The badge with the count shows from two sets, at the centre of the thumbnail.
    public Visibility BadgeVisibility => NailSets.Count >= 2 ? Visibility.Visible : Visibility.Collapsed;

    public string BadgeText => NailSets.Count.ToString(CultureInfo.InvariantCulture);

    // The dots take the nail colour where it reads on the fill (SupportStore.LineOn), else black or white.
    public Brush DotFill => new SolidColorBrush(SupportStore.LineOn(FillColour, DrawingStyle.NailColor));

    // The badge takes the black or the white that reads on the fill, and its text takes the other one.
    public Brush BadgeFill => new SolidColorBrush(BadgeColour);

    public Brush BadgeForeground => new SolidColorBrush(SupportStore.Contrasting(BadgeColour));

    private Windows.UI.Color FillColour => Swatch.Of(Background).Color;

    private Windows.UI.Color BadgeColour => SupportStore.Contrasting(FillColour);

    // The "…" button of the row: a 3D support has no action, so its button is disabled, with the reason as help text.
    public bool CanEdit => !Is3D;

    public string ActionsHelp => Is3D ? Unavailable.Find("support.3d")!.Reason : "Edits, renames or removes this support.";

    public string ActionsName => "Edit or remove " + Name;

    // One id per row (tests/ui/automation-ids.md, Supports): supports.support<N>-actions-button.
    public string ActionsId => "supports.support" + Id.ToString(CultureInfo.InvariantCulture) + "-actions-button";
}

// The nail sets of a 2D support on its list thumbnail: their count, and the dots of the nails of a single set once they are read.
// Dots is set on the UI thread (SupportsPage.xaml.cs), and its change is raised so that the thumbnail draws the dots.
internal sealed class SupportNailSets : INotifyPropertyChanged
{
    private Geometry? _dots;

    public SupportNailSets(int count)
    {
        Count = count;
    }

    public int Count { get; }

    // The dots of the nails in the thumbnail, null until they are read.
    public Geometry? Dots
    {
        get => _dots;
        set
        {
            _dots = value;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Dots)));
        }
    }

    public event PropertyChangedEventHandler? PropertyChanged;
}

// An exclusion zone of a support: a shape (and the polyline of a free silhouette), centred at X, Y mm from the centre
// of the owning support (X to the right, Y up, as the core writes them). SupportId is the support whose shape it was
// copied from, when there is one that still has the same shape.
internal sealed class ZoneItem : INotifyPropertyChanged
{
    private uint _supportId;
    private ShapeSpec _spec;
    private double[]? _polyline;
    private double _x;
    private double _y;

    public ZoneItem(uint supportId, ShapeSpec spec, double[]? polyline, double x, double y)
    {
        _supportId = supportId;
        _spec = spec;
        _polyline = polyline;
        _x = x;
        _y = y;
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    // The support the shape was copied from; 0 when none.
    public uint SupportId => _supportId;

    public ShapeSpec Spec => _spec;

    public double[]? Polyline => _polyline;

    public string Name => _spec.Shape;

    public double X
    {
        get => _x;
        set
        {
            _x = value;
            Raise(nameof(X), nameof(Summary));
        }
    }

    public double Y
    {
        get => _y;
        set
        {
            _y = value;
            Raise(nameof(Y), nameof(Summary));
        }
    }

    // "Circle, 80 × 80 mm, centre at X 100 mm, Y 100 mm".
    public string Summary => _spec.Shape + ", " + SupportText.Number(_spec.WidthMm) + " × " + SupportText.Number(_spec.HeightMm)
        + " mm, centre at X " + SupportText.Number(_x) + " mm, Y " + SupportText.Number(_y) + " mm";

    // Copies the shape of a support into the zone. The position is kept.
    public void Bind(SupportItem support)
    {
        _supportId = support.Id;
        _spec = support.Spec;
        _polyline = support.Polyline;
        Raise(nameof(Name), nameof(Spec), nameof(Summary));
    }

    // A copy for the editor: the editor works on copies, and the support keeps its own zones until it is saved.
    public ZoneItem Copy()
    {
        return new ZoneItem(_supportId, _spec, _polyline, _x, _y);
    }

    private void Raise(params string[] properties)
    {
        foreach (string property in properties)
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(property));
    }
}

// The polylines the backend resolves (flat x, y pairs in mm, origin at the centre) as polygons of the preview.
internal static class SupportPoints
{
    // The polyline drawn in a square of the given side, with its proportions, centred.
    public static PointCollection? Fit(double[] polyline, double size)
    {
        double scale = FitScale(polyline, size);
        return scale > 0 ? Place(polyline, 0, 0, scale, size / 2) : null;
    }

    // The scale (px per mm) of Fit: the longer side of the box of the polyline spans the square. Zero when Fit draws nothing.
    public static double FitScale(double[] polyline, double size)
    {
        if (polyline.Length < 6)
            return 0;
        Rect box = Bounds(polyline);
        double extent = Math.Max(box.Width, box.Height);
        return extent > 0 ? size / extent : 0;
    }

    // The nails (mm from the centre, y up) as points, placed as Fit places the outline in a square of the given side: the same scale
    // and the same centre. Null when Fit draws no outline.
    public static List<Point>? FitNails(double[] polyline, IEnumerable<(double X, double Y)> nails, double size)
    {
        double scale = FitScale(polyline, size);
        if (scale <= 0)
            return null;
        double centre = size / 2;
        var points = new List<Point>();
        foreach ((double x, double y) in nails)
            points.Add(new Point(StageMapping.PixelX(centre, x, scale), StageMapping.PixelY(centre, y, scale)));
        return points;
    }

    // The polyline moved by (dx, dy) mm, at `scale` pixels per mm, around the pixel (centre, centre).
    public static PointCollection Place(double[] polyline, double dx, double dy, double scale, double centre)
    {
        PointCollection points = new PointCollection();
        for (int i = 0; i + 1 < polyline.Length; i += 2)
            points.Add(new Point(StageMapping.PixelX(centre, polyline[i] + dx, scale), StageMapping.PixelY(centre, polyline[i + 1] + dy, scale)));
        return points;
    }

    public static Rect Bounds(double[] polyline)
    {
        double minX = double.MaxValue, maxX = double.MinValue, minY = double.MaxValue, maxY = double.MinValue;
        for (int i = 0; i + 1 < polyline.Length; i += 2)
        {
            minX = Math.Min(minX, polyline[i]);
            maxX = Math.Max(maxX, polyline[i]);
            minY = Math.Min(minY, polyline[i + 1]);
            maxY = Math.Max(maxY, polyline[i + 1]);
        }
        return polyline.Length < 2 ? new Rect() : new Rect(minX, minY, maxX - minX, maxY - minY);
    }
}

internal static class SupportText
{
    // A length in mm, without its unit: 200, 12.5, -3.
    public static string Number(double value)
    {
        return value.ToString("0.#", CultureInfo.InvariantCulture);
    }
}
