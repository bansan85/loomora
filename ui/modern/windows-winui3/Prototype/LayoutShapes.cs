// The shapes of a nail layout as the composition stage draws them (JobStage.SetLayoutShapes). Positions are in mm from
// the centre of the support, X to the right and Y down, as the stage draws them.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

// The outline of the support: a closed polyline (the last point joins the first one).
public record SupportOutlineMm(IReadOnlyList<(double X, double Y)> Points);

// A nail of the layout: its number, its centre and its diameter, in mm.
public record LayoutNailMm(int Id, double X, double Y, double DiameterMm);
