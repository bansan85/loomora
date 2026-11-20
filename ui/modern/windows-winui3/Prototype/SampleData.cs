// Static sample values of the prototype: the same on every run, no file access.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal sealed record NailRow(int Id, int X, int Y, double Diameter, string Type);

internal sealed record SpoolRow(string Name, string Colour, string Opacity, double Diameter, int LengthM, string Domain);

internal static class SampleData
{
    public const string Banner = "Sample data, not your project";

    // One project with 1 frame, 1 layout, 1 image, 2 spools, 1 result.
    public const int Frames = 1;
    public const int Layouts = 1;
    public const int Images = 1;
    public const int Spools = 2;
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

    public static readonly IReadOnlyList<SpoolRow> SpoolRows = new[]
    {
        new SpoolRow("Spool 1", "Black", "100 %", 0.3, 120, "Exterior"),
        new SpoolRow("Spool 2", "White", "100 %", 0.3, 80, "Exterior"),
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
