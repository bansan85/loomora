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

// A nail layout: its nails are placed in a frame of FrameMm × FrameMm, on its shape. The support it is
// computed on is chosen in Computation, not here. Its exclusion zones and nails are edited in place.
internal sealed record LayoutRow(
    string Name,
    string Shape,
    int Count,
    string Placement,
    double DiameterMm,
    ObservableCollection<string> Zones,
    ObservableCollection<NailEntry> Nails)
{
    public const int FrameMm = 200;

    public string Summary => Shape + ", " + Count + " nails";

    // The thumbnail of the layout: its nails as dots in the frame (the same drawing as the layout preview). A layout
    // without nails shows dots along its outline, so that the shape is still drawn.
    public Geometry Thumbnail => Nails.Count > 0
        ? Previews.NailDots(FrameMm, FrameMm, Nails, 48)
        : Previews.OutlineDots(Shape, FrameMm, FrameMm, 48);
}

// A path of the project: a computed result, followed in the workshop from step 1 up to Steps.
internal sealed record PathRow(string Name, string Summary, int Steps, int Step)
{
    public string Progress => Step > 0 ? "Step " + Step + " of " + Steps : "Not started";
}

internal sealed record SpoolRow(string Name, string Colour, string Hex, double Diameter, int LengthM)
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

    // The 200 nails of the sample round frame (200 mm): nail 1 on the right, then counter-clockwise on the
    // screen, evenly spaced on a circle of radius 100 mm centred at (100, 100). Used by the layouts, the AR session and the workshop.
    public static readonly IReadOnlyList<NailRow> Nails = Enumerable.Range(1, 200)
        .Select(id =>
        {
            double angle = 2 * Math.PI * (id - 1) / 200;
            return new NailRow(id, (int)Math.Round(100 + 100 * Math.Cos(angle)), (int)Math.Round(100 + 100 * Math.Sin(angle)), 1.2, "Round");
        })
        .ToList();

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

    // Mutable: a layout added in the editor joins the list (local state only, as the other edits).
    public static readonly ObservableCollection<LayoutRow> LayoutRows = new(new[]
    {
        new LayoutRow(
            "Round, 200 nails", "Circle", 200, "Evenly along the outline", 1.2,
            new ObservableCollection<string> { "Zone 1: circle, 30 mm, top", "Zone 2: rectangle, 20 by 10 mm, bottom" },
            new ObservableCollection<NailEntry>(Nails.Select(nail => new NailEntry(nail.Id, nail.X, nail.Y, "")))),
        new LayoutRow(
            "Heart, 250 nails", "Heart", 250, "Denser where the image is darker", 1.2,
            new ObservableCollection<string>(),
            new ObservableCollection<NailEntry>()),
    });

    public static readonly IReadOnlyList<SpoolRow> Spools = new[]
    {
        new SpoolRow("Spool 1", "Black", "#1E1E1E", 0.3, 120),
        new SpoolRow("Spool 2", "White", "#F4F4F0", 0.3, 80),
        new SpoolRow("Spool 3", "Cyan", "#1FA8D6", 0.3, 60),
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
