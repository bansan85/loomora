// Static sample values of the prototype: the same on every run, no file access.
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Linq;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

internal sealed record NailRow(int Id, int X, int Y, double Diameter, string Type);

// A picture of the project, as imported (its import edit is already applied).
internal sealed record ImageRow(string Name, string Kind, string Size)
{
    public string Summary => Kind + ", " + Size;

    // Solid shapes (flat black and white) use the vector mode; photographs use the photographic algorithms.
    public bool IsSolid => Kind.StartsWith("Flat", StringComparison.Ordinal);
}

// A nail of a layout, as the table edits it. Positions are in mm from the top left corner of the support.
internal sealed class NailEntry
{
    public NailEntry(int id, double x, double y, string label)
    {
        Id = id;
        X = x;
        Y = y;
        Label = label;
    }

    public int Id { get; }

    public double X { get; set; }

    public double Y { get; set; }

    public string Label { get; set; }
}

// A support: flat (2D) now, 3D planned for a later version.
internal sealed record SupportRow(string Name, bool Is3D, string Shape, int WidthMm, int HeightMm)
{
    public string Summary => (Is3D ? "3D, planned" : "2D") + ", " + Shape + ", " + WidthMm + " × " + HeightMm + " mm";

    // Outline for the list thumbnail (48 px).
    public PointCollection? Outline => ShapeOutline.Points(Shape, WidthMm, HeightMm, 48);
}

// A nail layout, placed on one support. Its exclusion zones and nails are edited in place.
internal sealed record LayoutRow(
    string Name,
    string Support,
    string Shape,
    int Count,
    string Placement,
    double DiameterMm,
    ObservableCollection<string> Zones,
    ObservableCollection<NailEntry> Nails)
{
    public string Summary => Support + ", " + Count + " nails";

    // Outline of the support the layout sits on, for the thumbnails.
    public PointCollection? Outline => SampleData.SupportRows.FirstOrDefault(support => support.Name == Support)?.Outline;

    // The nails on the support, for the thumbnails (the same drawing as the layout preview).
    public Geometry? NailDots
    {
        get
        {
            SupportRow? support = SampleData.SupportRows.FirstOrDefault(candidate => candidate.Name == Support);
            return support == null ? null : Previews.NailDots(support, Nails, 48);
        }
    }
}

// A path of the project: a computed result, followed in the workshop from step 1 up to Steps.
internal sealed record PathRow(string Name, string Summary, int Steps, int Step)
{
    public string Progress => Step > 0 ? "Step " + Step + " of " + Steps : "Not started";
}

internal sealed record SpoolRow(string Name, string Colour, string Hex, double Diameter, int LengthM, string Domain)
{
    public Brush Fill => Swatch.Of(Hex);

    public string Summary => Colour + ", " + Diameter.ToString("0.0") + " mm, " + LengthM + " m";
}

internal static class SampleData
{
    public const string Banner = "Sample data, not your project";

    public static readonly IReadOnlyList<string> RecentProjects = new[]
    {
        "Sample project: portrait",
        "Sample project: heart",
        "Sample project: landscape",
    };

    // 12 nails around a circle of 200 mm: id, x and y in mm, diameter in mm, type. Used by the AR session.
    public static readonly IReadOnlyList<NailRow> Nails = new[]
    {
        new NailRow(1, 200, 100, 1.2, "Round"),
        new NailRow(2, 187, 150, 1.2, "Round"),
        new NailRow(3, 150, 187, 1.2, "Round"),
        new NailRow(4, 100, 200, 1.2, "Round"),
        new NailRow(5, 50, 187, 1.2, "Round"),
        new NailRow(6, 13, 150, 1.2, "Round"),
        new NailRow(7, 0, 100, 1.2, "Round"),
        new NailRow(8, 13, 50, 1.2, "Round"),
        new NailRow(9, 50, 13, 1.2, "Round"),
        new NailRow(10, 100, 0, 1.2, "Round"),
        new NailRow(11, 150, 13, 1.2, "Round"),
        new NailRow(12, 187, 50, 1.2, "Round"),
    };

    // Images of the project. Imports add to it for the session only (no file is written).
    public static readonly ObservableCollection<ImageRow> Images = new ObservableCollection<ImageRow>
    {
        new ImageRow("Portrait", "Photo with shades", "2400 × 3000 px"),
        new ImageRow("Heart", "Flat black and white", "1600 × 1600 px"),
    };

    public static readonly IReadOnlyList<SupportRow> SupportRows = new[]
    {
        new SupportRow("Round frame", false, "Circle", 200, 200),
        new SupportRow("Heart frame", false, "Heart", 180, 170),
        new SupportRow("Box frame", true, "Box", 100, 100),
    };

    public static readonly IReadOnlyList<LayoutRow> LayoutRows = new[]
    {
        new LayoutRow(
            "Round, 200 nails", "Round frame", "Circle", 200, "Evenly along the outline", 1.2,
            new ObservableCollection<string> { "Zone 1: circle, 30 mm, top", "Zone 2: rectangle, 20 by 10 mm, bottom" },
            new ObservableCollection<NailEntry>(Nails.Select(nail => new NailEntry(nail.Id, nail.X, nail.Y, "")))),
        new LayoutRow(
            "Heart, 250 nails", "Heart frame", "Heart", 250, "Denser where the image is darker", 1.2,
            new ObservableCollection<string>(),
            new ObservableCollection<NailEntry>()),
    };

    public static readonly IReadOnlyList<SpoolRow> Spools = new[]
    {
        new SpoolRow("Spool 1", "Black", "#1E1E1E", 0.3, 120, "Exterior"),
        new SpoolRow("Spool 2", "White", "#F4F4F0", 0.3, 80, "Exterior"),
        new SpoolRow("Spool 3", "Cyan", "#1FA8D6", 0.3, 60, "Interior"),
    };

    // Paths of the project (results): one per computation. A path with a step above 0 is in progress.
    // Mutable: the workshop stores the step reached when it leaves a path.
    public static readonly List<PathRow> PathRows = new()
    {
        new PathRow("Result 1", "Circle, 200 nails, 3000 lines", 3000, 124),
        new PathRow("Result 2", "Heart, 250 nails, 2000 lines", 2000, 0),
    };

    // Player sequence: nail numbers of the first steps (the sequence then repeats). Sample only.
    public static readonly IReadOnlyList<int> PlayerSequence = new[] { 84, 154, 3, 89 };

    public static readonly IReadOnlyList<string> BluetoothDevices = new[]
    {
        "Sample phone (Bluetooth)",
        "Sample tablet (Bluetooth)",
    };

    public static readonly IReadOnlyList<string> ConnectedDevices = new[]
    {
        "Sample phone, 192.168.1.20",
        "Sample tablet, 192.168.1.21",
    };

    public static readonly IReadOnlyList<string> Printers = new[]
    {
        "Sample printer A4",
        "Sample printer A3",
    };
}
