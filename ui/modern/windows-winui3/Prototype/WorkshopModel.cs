// Model of the workshop: the results as the page owns them (renamed, deleted and stepped here only, SampleData is
// not changed), and the sample sequence that the player, the length and the unweaving read.
using System;
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

// A result of the workshop: a copy of a sample path, owned by the workshop page.
internal sealed class WorkshopResult
{
    public WorkshopResult(PathRow row)
    {
        Name = row.Name;
        Summary = row.Summary;
        Steps = row.Steps;
        Step = row.Step;
    }

    public string Name { get; set; }

    public string Summary { get; }

    public int Steps { get; }

    // The nail step reached (0 when not started).
    public int Step { get; set; }

    public string Progress => Step > 0 ? "Step " + Step + " of " + Steps : "Not started";
}

internal static class WorkshopSample
{
    public const int NailCount = 200;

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
}
