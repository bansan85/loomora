// The workshop of one stored result (loomora_workshop.h): the words of each step come from loomora_workshop_describe,
// in the winding convention the Settings page stores (relative to travel, dial, technical CW or CCW). The page chooses
// only the step index and the convention; no step logic lives in C#. The reader keeps its own copy of the sequence, so
// it stays valid after the project it was opened from is closed. Source: tasks.md T079, contracts/ui-session.md
// (Workshop), core/include/loomora_workshop.h.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

namespace Loomora.WinUI.Session;

// The winding conventions of loomora_workshop_describe (LOOMORA_WINDING_*).
internal static class WindingConvention
{
    public const int Relative = 0;
    public const int Dial = 1;
    public const int TechnicalCw = 2;
    public const int TechnicalCcw = 3;

    // The convention of a winding token of settings.json (data-model.md). "technical" is the stored names CW / CCW, the
    // one technical choice of the Settings page; any other token is relative to travel.
    public static int FromToken(string token) => token switch
    {
        "dial" => Dial,
        "technical" => TechnicalCw,
        _ => Relative,
    };
}

// One step described: its number (1-based) and the steps of the result, the nail of the step and of the next one
// (0 at the last step), the spool index of the step, the stored rotation, and the line of the step.
internal sealed record WorkshopStep(ulong Step, ulong Steps, uint Nail, uint NextNail, uint SpoolIndex,
                                    bool Counterclockwise, string Line);

// The answer of loomora_workshop_unweave: Found with the step, NotFound, Ambiguous (several steps match), or Refused.
internal enum UnweaveOutcome
{
    Found,
    NotFound,
    Ambiguous,
    Refused,
}

internal readonly record struct UnweaveAnswer(UnweaveOutcome Outcome, ulong Step);

internal sealed unsafe class WorkshopReader : IDisposable
{
    private const int ErrCapacity = -2; // LOOMORA_ERR_CAPACITY: the line is not written, the length is in the step

    // The window the unweaving search looks in: the last 20 steps up to the current one (kUnweaveWindow).
    public const int UnweaveWindow = 20;

    private nint handle;

    private WorkshopReader(nint handle)
    {
        this.handle = handle;
    }

    // Opens one result of the project reader; null when it cannot be opened (unknown result, a layout missing from it).
    // The reader lock is taken: a worker thread may be reading the same file.
    public static WorkshopReader? Open(nint reader, uint result)
    {
        if (reader == 0)
            return null;
        int rc;
        nint workshop;
        lock (BlockSources.ReaderLock)
            rc = Native.WorkshopOpen(reader, result, out workshop);
        return rc == 0 && workshop != 0 ? new WorkshopReader(workshop) : null;
    }

    // The step described in the convention, or null when it is outside 1 to steps or the reader is closed. Two calls:
    // the length of the line first (the capacity error fills the step), then the line itself.
    public WorkshopStep? Describe(ulong step, int convention)
    {
        if (handle == 0)
            return null;
        Native.LoomoraWorkshopStep info = default;
        int rc = Native.WorkshopDescribe(handle, step, convention, &info, null, 0);
        if (rc != 0 && rc != ErrCapacity)
            return null;
        byte[] line = new byte[(int)info.LineLen];
        if (line.Length > 0)
        {
            fixed (byte* buffer = line)
                rc = Native.WorkshopDescribe(handle, step, convention, &info, buffer, (nuint)line.Length);
            if (rc != 0)
                return null;
        }
        return new WorkshopStep(info.Step, info.Steps, info.Nail, info.NextNail, info.SpoolIndex, info.Rotation == 1,
                                Encoding.UTF8.GetString(line));
    }

    // The search of the "I am lost" wizard (loomora_workshop_unweave): the nails the person undid, last touched first,
    // are searched in the window up to currentStep. The backend decides found, not found or ambiguous.
    public UnweaveAnswer Unweave(ulong currentStep, IReadOnlyList<uint> nails)
    {
        if (handle == 0 || nails.Count == 0)
            return new UnweaveAnswer(UnweaveOutcome.Refused, 0);
        uint[] array = nails.ToArray();
        ulong found = 0;
        int rc;
        fixed (uint* pointer = array)
            rc = Native.WorkshopUnweave(handle, currentStep, pointer, (nuint)array.Length, &found);
        return rc switch
        {
            0 => new UnweaveAnswer(UnweaveOutcome.Found, found),
            Native.ErrNotFound => new UnweaveAnswer(UnweaveOutcome.NotFound, 0),
            Native.ErrAmbiguous => new UnweaveAnswer(UnweaveOutcome.Ambiguous, 0),
            _ => new UnweaveAnswer(UnweaveOutcome.Refused, 0),
        };
    }

    // The steps of the same window whose nails are the nails given, in the same order: the candidates the wizard shows
    // when the backend answers ambiguous (loomora_workshop_unweave gives only the count, not the steps). The nails and
    // the spool and rotation of each step come from Describe; the backend stays the authority on found or not.
    public List<WorkshopStep> StepsMatching(ulong currentStep, IReadOnlyList<uint> nails, int convention)
    {
        var matches = new List<WorkshopStep>();
        if (handle == 0 || nails.Count == 0 || currentStep < 1)
            return matches;
        ulong first = currentStep > (ulong)UnweaveWindow ? currentStep - UnweaveWindow + 1 : 1;
        for (ulong t = first; t <= currentStep; t++)
        {
            bool match = true;
            for (int j = 0; match && j < nails.Count; j++)
            {
                if ((ulong)j >= t)
                {
                    match = false;
                    break;
                }
                WorkshopStep? earlier = Describe(t - (ulong)j, convention);
                match = earlier != null && earlier.Nail == nails[j];
            }
            if (match && Describe(t, convention) is WorkshopStep step)
                matches.Add(step);
        }
        return matches;
    }

    public void Dispose()
    {
        if (handle == 0)
            return;
        Native.WorkshopClose(handle);
        handle = 0;
    }
}
