// The supports of the supports page, with their exclusion zones. They are kept in the page's own model: the sample
// rows of SampleData (SupportRow) are read by the other pages and stay fixed. An exclusion zone is a support of the
// list, placed at a position in mm from the centre of the support that owns the zone.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// A support: its identity, its name, its kind (2D, or 3D planned), its shape, the name of its SVG file (free silhouette
// only) and its exclusion zones. The identity does not change when the support is saved, so that the zones of the
// other supports still name it.
internal sealed record SupportItem(string Id, string Name, bool Is3D, ShapeSpec Spec, string? SvgName,
    IReadOnlyList<ZoneItem> Zones)
{
    public string Summary => (Is3D ? "3D, planned" : "2D") + ", " + Spec.Shape + ", "
        + SupportText.Number(Spec.WidthMm) + " × " + SupportText.Number(Spec.HeightMm) + " mm";

    // Outline for the list thumbnail (48 px). A free silhouette has none here.
    public PointCollection? Outline => ShapeOutline.Points(Spec.Shape, Spec.WidthMm, Spec.HeightMm, 48, Spec.Details);

    // The support of a sample row: its default shape details and no zone.
    public static SupportItem From(SupportRow row)
    {
        return new SupportItem(Guid.NewGuid().ToString("N"), row.Name, row.Is3D,
            new ShapeSpec(row.Shape, row.WidthMm, row.HeightMm, new ShapeDetails()), null, Array.Empty<ZoneItem>());
    }
}

// An exclusion zone of a support: another support of the list (SupportId), centred at X, Y mm from the centre of the
// owning support (X to the right, Y downwards, as the screen). The name and the shape are those of the other support,
// copied when the zone is bound to it, so that the list can show them.
internal sealed class ZoneItem : INotifyPropertyChanged
{
    private string? _supportId;
    private string _name;
    private ShapeSpec _spec;
    private double _x;
    private double _y;

    public ZoneItem(string? supportId, string name, ShapeSpec spec, double x, double y)
    {
        _supportId = supportId;
        _name = name;
        _spec = spec;
        _x = x;
        _y = y;
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    // The support the zone excludes; null only for a zone whose support was removed from the list.
    public string? SupportId => _supportId;

    public string Name => _name;

    // The shape and the size of the excluded support.
    public ShapeSpec Spec => _spec;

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

    // "Round frame, centre at X 0 mm, Y 0 mm".
    public string Summary => _name + ", centre at X " + SupportText.Number(_x) + " mm, Y " + SupportText.Number(_y) + " mm";

    // Binds the zone to a support of the list: its name and its shape follow it. The position is kept.
    public void Bind(SupportItem support)
    {
        _supportId = support.Id;
        _name = support.Name;
        _spec = support.Spec;
        Raise(nameof(Name), nameof(Spec), nameof(Summary));
    }

    // A copy for the editor: the editor works on copies, and the support keeps its own zones until it is saved.
    public ZoneItem Copy()
    {
        return new ZoneItem(_supportId, _name, _spec, _x, _y);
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
