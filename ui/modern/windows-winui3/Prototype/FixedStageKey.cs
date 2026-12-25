// The inputs of one draw of the stage on the Fixed nails tab. Two keys are the same when a draw from one would give the same
// picture as a draw from the other. The page draws again only when its key changes. Arrays compare by content.
using System;
using System.Linq;

namespace Loomora.WinUI.Prototype;

internal sealed class FixedStageKey
{
    public FixedStageKey(uint supportId, string? background, double[] outline, bool readOnly, NailingAreaHandles handles,
                         (double X, double Y)[]? area, (double X, double Y) offset, double minDistanceMm, bool showArea,
                         LayoutNailMm[] nails)
    {
        SupportId = supportId;
        Background = background;
        Outline = outline;
        ReadOnly = readOnly;
        Handles = handles;
        Area = area;
        Offset = offset;
        MinDistanceMm = minDistanceMm;
        ShowArea = showArea;
        Nails = nails;
    }

    // The support: its id, its colour and its outline (flat X, Y pairs in mm).
    internal uint SupportId { get; }
    internal string? Background { get; }
    internal double[] Outline { get; }

    // The stage: read only, and the handles of the nailing area.
    internal bool ReadOnly { get; }
    internal NailingAreaHandles Handles { get; }

    // The layout: the nailing area and whether it is shown, the layout offset in mm, and the minimum distance in mm.
    internal (double X, double Y)[]? Area { get; }
    internal bool ShowArea { get; }
    internal (double X, double Y) Offset { get; }
    internal double MinDistanceMm { get; }

    // The nails of the layout, in mm from the centre of the support.
    internal LayoutNailMm[] Nails { get; }

    // Whether another key holds the same inputs.
    public bool SameAs(FixedStageKey other) =>
        SupportId == other.SupportId && Background == other.Background && ReadOnly == other.ReadOnly
        && Handles == other.Handles && Offset.Equals(other.Offset) && MinDistanceMm.Equals(other.MinDistanceMm)
        && ShowArea == other.ShowArea && Outline.SequenceEqual(other.Outline) && SameArea(Area, other.Area)
        && Nails.SequenceEqual(other.Nails);

    // Both null, or both non-null with the same points.
    private static bool SameArea((double X, double Y)[]? a, (double X, double Y)[]? b) =>
        a == null ? b == null : b != null && a.SequenceEqual(b);
}
