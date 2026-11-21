// The supports of the supports page, with their exclusion zones. They are kept in the page's own model: the sample
// rows of SampleData (SupportRow) are read by the other pages and stay fixed. A zone is positioned in mm from the
// centre of its support.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// A support: its name, its kind (2D, or 3D planned), its shape, the name of its SVG file (free silhouette only) and
// its exclusion zones. A change of a support replaces its record in the list.
internal sealed record SupportItem(string Name, bool Is3D, ShapeSpec Spec, string? SvgName, IReadOnlyList<ZoneItem> Zones)
{
    public string Summary => (Is3D ? "3D, planned" : "2D") + ", " + Spec.Shape + ", "
        + SupportText.Number(Spec.WidthMm) + " × " + SupportText.Number(Spec.HeightMm) + " mm";

    // Outline for the list thumbnail (48 px). A free silhouette has none here.
    public PointCollection? Outline => ShapeOutline.Points(Spec.Shape, Spec.WidthMm, Spec.HeightMm, 48, Spec.Details);

    // The support of a sample row: its default shape details and no zone.
    public static SupportItem From(SupportRow row)
    {
        return new SupportItem(row.Name, row.Is3D, new ShapeSpec(row.Shape, row.WidthMm, row.HeightMm, new ShapeDetails()),
            null, Array.Empty<ZoneItem>());
    }
}

// An exclusion zone of a support, as the zone editor edits it. The list shows its changes through INotifyPropertyChanged.
internal sealed class ZoneItem : INotifyPropertyChanged
{
    private string _name;
    private ShapeSpec _spec;
    private double _x;
    private double _y;

    public ZoneItem(string name, ShapeSpec spec, double x, double y)
    {
        _name = name;
        _spec = spec;
        _x = x;
        _y = y;
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    public string Name
    {
        get => _name;
        set
        {
            _name = value;
            Raise(nameof(Name));
        }
    }

    public ShapeSpec Spec
    {
        get => _spec;
        set
        {
            _spec = value;
            Raise(nameof(Spec), nameof(Summary));
        }
    }

    // Centre of the zone, in mm from the centre of the support (X to the right, Y downwards, as the screen).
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

    // The shape and the size of the zone, and its centre: "Circle, 20 × 20 mm, centre at X 0 mm, Y 0 mm".
    public string Summary => _spec.Shape + ", " + SupportText.Number(_spec.WidthMm) + " × " + SupportText.Number(_spec.HeightMm)
        + " mm, centre at X " + SupportText.Number(_x) + " mm, Y " + SupportText.Number(_y) + " mm";

    // A copy for the editor: the editor works on copies, and the support keeps its own zones until it is saved.
    public ZoneItem Copy()
    {
        return new ZoneItem(_name, _spec, _x, _y);
    }

    private void Raise(params string[] properties)
    {
        foreach (string property in properties)
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(property));
    }
}

// The results computed from a support. SampleData does not link a result to a support (a PathRow only holds a summary
// text), so no result depends on a support yet: the count is 0 and nothing is asked before a change. A result that
// records the support it was computed from is counted here.
internal static class SupportResults
{
    public static int CountUsing(SupportItem support)
    {
        return 0;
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
