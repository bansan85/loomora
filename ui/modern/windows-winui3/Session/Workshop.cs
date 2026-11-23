// The workshop of one stored result (loomora_workshop.h): the words of each step come from loomora_workshop_describe,
// in the winding convention the Settings page stores (relative to travel, dial, technical CW or CCW). The page chooses
// only the step index and the convention; no step logic lives in C#. The reader keeps its own copy of the sequence, so
// it stays valid after the project it was opened from is closed. Source: tasks.md T079, contracts/ui-session.md
// (Workshop), core/include/loomora_workshop.h.
using System;
using System.Text;

namespace Loomora.WinUI.Session;

// The winding conventions of loomora_workshop_describe (LOOMORA_WINDING_*).
internal static class WindingConvention
{
    public const int Relative = 0;
    public const int Dial = 1;
    public const int TechnicalCw = 2;
    public const int TechnicalCcw = 3;
}

// One step described: its number (1-based) and the steps of the result, the nail of the step and of the next one
// (0 at the last step), the spool index of the step, the stored rotation, and the line of the step.
internal sealed record WorkshopStep(ulong Step, ulong Steps, uint Nail, uint NextNail, uint SpoolIndex,
                                    bool Counterclockwise, string Line);

internal sealed unsafe class WorkshopReader : IDisposable
{
    private const int ErrCapacity = -2; // LOOMORA_ERR_CAPACITY: the line is not written, the length is in the step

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

    public void Dispose()
    {
        if (handle == 0)
            return;
        Native.WorkshopClose(handle);
        handle = 0;
    }
}
