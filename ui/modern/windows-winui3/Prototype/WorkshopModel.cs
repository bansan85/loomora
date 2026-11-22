// Model of the workshop: the results as the page owns them (renamed, deleted and stepped here only, SampleData is
// not changed), and the sample sequence that the player, the length and the unweaving read.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

// A result of the workshop: a copy of a sample path, owned by the workshop page.
internal sealed class WorkshopResult
{
    public WorkshopResult(PathRow row, bool interleaved)
    {
        Name = row.Name;
        Summary = row.Summary;
        Steps = row.Steps;
        Step = row.Step;
        Interleaved = interleaved;
    }

    public string Name { get; set; }

    public string Summary { get; }

    public int Steps { get; }

    // The nail step reached (0 when not started).
    public int Step { get; set; }

    // Wound with two or more spools: the unweaving asks the spool first.
    public bool Interleaved { get; }

    // Steps kept by the user, in ascending order.
    public List<int> Bookmarks { get; } = new List<int>();

    public string Progress => Step > 0 ? "Step " + Step + " of " + Steps : "Not started";
}

internal static class WorkshopSample
{
    public const int NailCount = 200;

    // The sample's first result is interleaved with two spools; the others use one spool.
    public static bool IsInterleaved(int resultIndex) => resultIndex == 0;

    // Nail at a step: the sample sequence, with step 124 showing its first nail (84). The sequence then repeats.
    public static int NailAt(int step)
    {
        int count = SampleData.PlayerSequence.Count;
        int index = ((step - 124) % count + count) % count;
        return SampleData.PlayerSequence[index];
    }

    public static NailRow NailById(int id)
    {
        return SampleData.Nails[id - 1];
    }

    // Length of the thread from the nail of the previous step to the nail of this step, in mm (straight between nails).
    public static double SegmentMm(int step)
    {
        NailRow from = NailById(NailAt(step - 1));
        NailRow to = NailById(NailAt(step));
        double dx = to.X - from.X;
        double dy = to.Y - from.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }

    // Thread used from the first nail (step 1) up to the given step, in metres.
    public static double UsedMetres(int step)
    {
        double mm = 0;
        for (int current = 2; current <= step; current++)
            mm += SegmentMm(current);
        return mm / 1000.0;
    }
}

// A bookmark of a result: a step, shown with the nail it is on.
internal sealed record WorkshopBookmark(int Step)
{
    public string Text => "Step " + Step + ", nail " + WorkshopSample.NailAt(Step);
}
