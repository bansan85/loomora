// The bounds of the number fields of the pages, outside the support shape (ShapeFieldRules). Each bound is the one the backend
// takes, named by its source, or the bound the page states where the backend takes any value (marked "page bound"). The label
// is the header of the field: the message names it.
namespace Loomora.WinUI.Prototype;

internal static class FieldRules
{
    // ---- Compute path (ComputePage): core/src/jobs/jobs.cpp ----

    public static FieldRule HatchingAngle(string label) => new FieldRule(label, 0, 180);

    public static FieldRule HatchingStep(string label) => new FieldRule(label, 1, 100);

    public static FieldRule CellSize(string label) => new FieldRule(label, 1, 100);

    public static readonly FieldRule Lambda = new FieldRule("Regularisation λ", 0, 1000);
    public static readonly FieldRule Iterations = new FieldRule("Iterations", 1, 1000000, Whole: true);
    public static readonly FieldRule Seed = new FieldRule("Seed", 0, 2147483647, Whole: true);
    public static readonly FieldRule Lines = new FieldRule("Number of lines", 1, 100000, Whole: true);
    public static readonly FieldRule MaxLength = new FieldRule("Maximum string length (m)", 0, 100000, OpenMinimum: true);
    public static readonly FieldRule ErrorThreshold = new FieldRule("Error threshold (%)", 0, 100);

    // An empty start nail is the first nail of the layout.
    public static readonly FieldRule StartNail = new FieldRule("Start nail", 0, 4294967295, Whole: true, Optional: true);

    // ---- Compute nails (ComputeNailsPage): core/src/placement/params.cpp ----

    public static readonly FieldRule LowThreshold = new FieldRule("Low threshold", 0, 255, Whole: true);
    public static readonly FieldRule HighThreshold = new FieldRule("High threshold", 0, 255, Whole: true);
    public static readonly FieldRule BlackWhiteThreshold = new FieldRule("Black and white threshold", 0, 255, Whole: true);
    public static readonly FieldRule Density = new FieldRule("Density (%)", 0, 100);
    public static readonly FieldRule GridSpacing = new FieldRule("Grid spacing (mm)", 1, 100);

    // The triangulation spacing: the backend refuses a spacing below 0.002 mm (core/src/placement/mesh.cpp); no maximum.
    public static readonly FieldRule TriangulationSpacing = new FieldRule("Spacing (mm)", 0.002);

    // The high threshold is refused below the low one (edge.high_threshold: must be at least low_threshold).
    public static string? HighThresholdProblem(double high, double low)
    {
        string? range = HighThreshold.Problem(high);
        if (range != null)
            return range;
        return high < low ? HighThreshold.Label + ": must be at least the low threshold" : null;
    }

    // ---- Layouts (LayoutsPage): core/src/placement/params.cpp, core/include/loomora_project.h ----

    // 0 is no maximum on the page; the backend takes 1 to 100000 for a maximum (max_nails).
    public static readonly FieldRule NailCount = new FieldRule("Number of nails", 0, 100000, Whole: true);

    public static readonly FieldRule NailDiameter = new FieldRule("Nail diameter (mm)", 0, 100, OpenMinimum: true);

    // A position is any finite number: both values must be finite (loomora_project.h).
    public static FieldRule Offset(string label) => new FieldRule(label);

    // ---- Path export (PathExportPage): core/src/exports/instructions.cpp, core/src/exports/machine.cpp ----

    public static readonly FieldRule SafetyMargin = new FieldRule("Safety margin (%)", 0, 100);
    public static readonly FieldRule FeedRate = new FieldRule("Feed rate", 0, 100000, OpenMinimum: true);

    // ---- Positioning (PositioningPage): the print margin, core/include/loomora_export.h ----

    public static readonly FieldRule Margin = new FieldRule("Margin (mm)", 0, 50);

    // ---- Spools (SpoolsPage): core/src/format/model/spool.cpp for the opacity; the other two are page bounds ----

    public static readonly FieldRule Opacity = new FieldRule("Opacity", 0.001, 1);
    public static readonly FieldRule SpoolDiameter = new FieldRule("Diameter (mm)", 0.1, 2);
    public static readonly FieldRule SpoolLength = new FieldRule("Length (m)", 1, 10000);

    // ---- Unweave (WorkshopDialogs): the nail numbers of a spool, 1 to the largest 32-bit number (page bound) ----

    public static readonly FieldRule NailNumber = new FieldRule("Nail number", 1, 4294967295, Whole: true);
}
