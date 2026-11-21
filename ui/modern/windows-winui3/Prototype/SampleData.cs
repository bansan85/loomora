// Static sample values of the prototype: the same on every run, no file access.
using System.Collections.Generic;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype;

internal sealed record NailRow(int Id, int X, int Y, double Diameter, string Type);

// A source picture, with its own crop and adjustments.
internal sealed record ImageRow(string Name, string Kind, string Crop, string Centring)
{
    // A circular crop shows as a disc in the list.
    public CornerRadius Thumbnail => Crop == "Circular" ? new CornerRadius(20) : new CornerRadius(4);
}

// A support: flat (2D) now, 3D planned for a later version.
internal sealed record SupportRow(string Name, bool Is3D, string Shape, int WidthMm, int HeightMm)
{
    public string Summary => (Is3D ? "3D, planned" : "2D") + ", " + Shape + ", " + WidthMm + " × " + HeightMm + " mm";
}

// A nail layout, placed on one support. Only a generated layout lists its nails.
internal sealed record LayoutRow(string Name, string Support, string Shape, int Count, string Placement, bool Generated)
{
    public string Summary => Support + ", " + Count + " nails";
}

internal sealed record SpoolRow(string Name, string Colour, string Hex, string Opacity, double Diameter, int LengthM, string Domain)
{
    public Brush Fill => Swatch.Of(Hex);

    public string Summary => Colour + ", " + Diameter.ToString("0.0") + " mm, " + LengthM + " m";
}

internal static class SampleData
{
    public const string Banner = "Sample data, not your project";

    public const int Results = 1;

    public static readonly IReadOnlyList<string> RecentProjects = new[]
    {
        "Sample project: portrait",
        "Sample project: heart",
        "Sample project: landscape",
    };

    // 12 nails around a circle of 200 mm: id, x and y in mm, diameter in mm, type.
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

    public static readonly IReadOnlyList<ImageRow> ImageRows = new[]
    {
        new ImageRow("Portrait", "Photo with shades", "Circular", "Centre on the subject"),
        new ImageRow("Heart", "Flat black and white", "Rectangular", "Centre on the frame"),
    };

    public static readonly IReadOnlyList<SupportRow> SupportRows = new[]
    {
        new SupportRow("Round frame", false, "Circle", 200, 200),
        new SupportRow("Heart frame", false, "Heart", 180, 170),
        new SupportRow("Box frame", true, "Box", 100, 100),
    };

    public static readonly IReadOnlyList<LayoutRow> LayoutRows = new[]
    {
        new LayoutRow("Round, 200 nails", "Round frame", "Circle", 200, "Evenly along the outline", true),
        new LayoutRow("Heart, 250 nails", "Heart frame", "Heart", 250, "Denser where the image is darker", false),
    };

    public static readonly IReadOnlyList<SpoolRow> Spools = new[]
    {
        new SpoolRow("Spool 1", "Black", "#1E1E1E", "100 %", 0.3, 120, "Exterior"),
        new SpoolRow("Spool 2", "White", "#F4F4F0", "100 %", 0.3, 80, "Exterior"),
        new SpoolRow("Spool 3", "Cyan", "#1FA8D6", "60 %", 0.3, 60, "Interior"),
    };

    public const string ResultName = "Result 1";
    public const string ResultRow = "Result 1: circle, 200 nails, 3000 lines, step 124 of 3000";
    public const int ResultStep = 124;
    public const int ResultSteps = 3000;
    public const string ResultProgress = "step 124 of 3000";

    // Player sequence: nail numbers of the first steps (the sequence then repeats up to 3000 steps).
    public static readonly IReadOnlyList<int> PlayerSequence = new[] { 84, 154, 3, 89 };
    public const string ActiveSpool = "Spool 1";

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
