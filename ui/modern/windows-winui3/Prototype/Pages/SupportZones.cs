// The supports of the supports page, read from the frames of the session, with their exclusion zones.
// A support is a frame of the project: its shape (the parameters the shape module takes) and its zones. An
// exclusion zone of the file format is a shape placed at a position in mm from the center of the frame, not a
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
// other member), its background and the resolved outline as stored (flat x, y pairs in mm, for the list thumbnail).
internal sealed record SupportItem(uint Id, string Name, bool Is3D, ShapeSpec Spec, double[]? Polyline,
    IReadOnlyList<ZoneItem> Zones, string Json, string Background, double[] StoredOutline)
{
    // The label a 3D frame carries in the list; a 2D row shows its name only.
    public string Summary => Is3D ? "3D, planned" : string.Empty;

    public Visibility SummaryVisibility => Is3D ? Visibility.Visible : Visibility.Collapsed;

    // The name a screen reader reads for the row.
    public string RowName => Is3D ? (Name.Length > 0 ? Name + ", " : string.Empty) + "3D, planned" : Name;

    // The text assistive technology and the UI tests read for a row of the list (the item is not a control).
    public override string ToString() => RowName;

    // Outline for the list thumbnail (48 px), from the stored polyline. A 3D frame has no preview.
    public PointCollection? Outline => Is3D ? null : SupportPoints.Fit(StoredOutline, 48);

    // The thumbnail fills the outline with the color of the support, and strokes it with the support outline of DrawingStyle, as the
    // thumbnails and the stages of the other pages do (its brush for this fill, and its thickness).
    public Brush OutlineFill => Swatch.Of(Background);

    public Brush OutlineStroke => DrawingStyle.SupportOutlineBrush(Swatch.Of(Background).Color);

    public double OutlineThickness => DrawingStyle.SupportThickness;

    // The "…" button of the row: a 3D support has no action, so its button is disabled, with the reason as help text.
    public bool CanEdit => !Is3D;

    public string ActionsHelp => Is3D ? Unavailable.Find("support.3d")!.Reason : "Edits, renames or removes this support.";

    public string ActionsName => "Edit or remove " + Name;

    // One id per row (tests/ui/automation-ids.md, Supports): supports.support<N>-actions-button.
    public string ActionsId => "supports.support" + Id.ToString(CultureInfo.InvariantCulture) + "-actions-button";
}

// An exclusion zone of a support: a shape (and the polyline of a free silhouette), centered at X, Y mm from the center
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

    // "Circle, 80 × 80 mm, center at X 100 mm, Y 100 mm".
    public string Summary => _spec.Shape + ", " + SupportText.Number(_spec.WidthMm) + " × " + SupportText.Number(_spec.HeightMm)
        + " mm, center at X " + SupportText.Number(_x) + " mm, Y " + SupportText.Number(_y) + " mm";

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

// The polylines the backend resolves (flat x, y pairs in mm, origin at the center) as polygons of the preview.
internal static class SupportPoints
{
    // The polyline drawn in a square of the given side, with its proportions, centered.
    public static PointCollection? Fit(double[] polyline, double size)
    {
        if (polyline.Length < 6)
            return null;
        Rect box = Bounds(polyline);
        double extent = Math.Max(box.Width, box.Height);
        if (extent <= 0)
            return null;
        return Place(polyline, 0, 0, size / extent, size / 2);
    }

    // The polyline moved by (dx, dy) mm, at `scale` pixels per mm, around the pixel (center, center).
    public static PointCollection Place(double[] polyline, double dx, double dy, double scale, double center)
    {
        PointCollection points = new PointCollection();
        for (int i = 0; i + 1 < polyline.Length; i += 2)
            points.Add(new Point(StageMapping.PixelX(center, polyline[i] + dx, scale), StageMapping.PixelY(center, polyline[i + 1] + dy, scale)));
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
