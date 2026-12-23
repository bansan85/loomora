// The nails of one layout in unmanaged memory: 88 bytes each in the layout of loomora_nail, so that the whole set can
// be handed to loomora_editor_replace_layout_nails without a copy. The labels are the few text values the backend keeps
// next to the nails (at most 64 bytes each), held by nail identifier.
//
// A set is read from the reader (the layout as it was opened or saved), from an import result, from a placement run, or
// cloned from a set the session staged. Reads of rows run on worker threads, so the members take `sync`.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace Loomora.WinUI.Session;

// One nail as NailSet.ReadRows gives it: Index is its position in the set, the other values are the nail's own.
internal sealed class NailRow
{
    internal NailRow(int index, uint id, double x, double y, string label)
    {
        Index = index;
        Id = id;
        X = x;
        Y = y;
        Label = label;
    }

    public int Index { get; }
    public uint Id { get; }
    public double X { get; }
    public double Y { get; }
    public string Label { get; }
}

internal sealed unsafe class NailSet : IDisposable
{
    private const int ReadStep = 4096; // the offset reads of the layout and the nail list (not the placement read)
    private const uint HasLabelFlag = 2; // bit 1 of loomora_nail.flags

    private readonly object sync = new object();
    private readonly Dictionary<uint, string> labels = new Dictionary<uint, string>();
    private Dictionary<uint, string> baseLabels = new Dictionary<uint, string>();
    private Native.LoomoraNail* items;
    private int count;
    private int capacity;
    private bool disposed;

    private NailSet(int capacity)
    {
        this.capacity = Math.Max(capacity, 4);
        items = (Native.LoomoraNail*)NativeMemory.Alloc((nuint)this.capacity, (nuint)sizeof(Native.LoomoraNail));
    }

    ~NailSet() => Free();

    // True when the nails were replaced since the set was read or committed (MarkReplaced). A label alone is not counted:
    // it is saved through its own call, which never has dependents.
    internal bool NailsChanged { get; private set; }

    // True when the replacement removes nails (the layout had some): a removal of nails a run uses asks first (FR-015).
    internal bool NailRemoved { get; private set; }

    // Marks the set as the replacement of the nails of a layout: it is saved as a whole, and `removesNails` (the layout
    // had nails) asks first when a computation uses the layout.
    internal void MarkReplaced(bool removesNails)
    {
        NailsChanged = true;
        NailRemoved = removesNails;
    }

    internal int Count
    {
        get
        {
            lock (sync)
                return count;
        }
    }

    internal static NailSet Empty() => new NailSet(4);

    // The layout in the reader, or null when it is not found or does not fit in memory. Called on a worker thread
    // with the reader lock held (BlockSources.ReaderLock).
    internal static NailSet? FromReader(nint reader, uint layout)
    {
        long total = Native.LayoutNailCount(reader, layout);
        if (total < 0 || total > int.MaxValue)
            return null;
        NailSet? set = null;
        try
        {
            set = new NailSet((int)total);
            for (long first = 0; first < total; first += ReadStep)
            {
                int step = (int)Math.Min(ReadStep, total - first);
                if (Native.LayoutReadNails(reader, layout, (ulong)first, (nuint)step, set.items + first) != step)
                {
                    set.Dispose();
                    return null;
                }
            }
            set.count = (int)total;
            for (int i = 0; i < set.count; i++)
            {
                if ((set.items[i].Flags & HasLabelFlag) == 0)
                    continue;
                string label = ReadReaderLabel(reader, layout, set.items[i].Id);
                if (label.Length > 0)
                    set.labels[set.items[i].Id] = label;
            }
            set.baseLabels = new Dictionary<uint, string>(set.labels);
            return set;
        }
        catch (OutOfMemoryException)
        {
            set?.Dispose();
            return null;
        }
    }

    // The nails of an import result (loomora_nail_list), all of them new to the layout. The list is not freed.
    internal static NailSet? FromList(nint list)
    {
        long total = Native.NailListCount(list);
        if (total < 0 || total > int.MaxValue)
            return null;
        NailSet? set = null;
        try
        {
            set = new NailSet((int)total);
            for (long first = 0; first < total; first += ReadStep)
            {
                int step = (int)Math.Min(ReadStep, total - first);
                if (Native.NailListRead(list, (ulong)first, (nuint)step, set.items + first) != step)
                {
                    set.Dispose();
                    return null;
                }
            }
            set.count = (int)total;
            for (int i = 0; i < set.count; i++)
            {
                if ((set.items[i].Flags & HasLabelFlag) == 0)
                    continue;
                string label = ReadListLabel(list, i);
                if (label.Length > 0)
                    set.labels[set.items[i].Id] = label;
            }
            return set;
        }
        catch (OutOfMemoryException)
        {
            set?.Dispose();
            return null;
        }
    }

    // The nails placed by a run (loomora_placement_read, spec 005): all of them new, with no label. The handle is not
    // freed. Called on the worker thread that ran the placement; null when the nails do not fit in memory.
    internal static NailSet? FromPlacement(nint placement)
    {
        long total = Native.PlacementCount(placement);
        if (total < 0 || total > int.MaxValue)
            return null;
        NailSet? set = null;
        try
        {
            set = new NailSet((int)total);
            // loomora_placement_read copies every nail in one call and refuses a buffer smaller than the count
            // (LOOMORA_ERR_CAPACITY), so the whole set is read at once.
            if (total > 0 && Native.PlacementRead(placement, set.items, (nuint)total) != total)
            {
                set.Dispose();
                return null;
            }
            set.count = (int)total;
            return set;
        }
        catch (OutOfMemoryException)
        {
            set?.Dispose();
            return null;
        }
    }

    // A private copy of the nails the caller gives (a fixed nail set being saved, or the stored nails of a result). The
    // copy carries no labels. Throws OutOfMemoryException when the memory cannot be allocated.
    internal static NailSet FromNails(IReadOnlyList<Native.LoomoraNail> nails)
    {
        var set = new NailSet(nails.Count);
        for (int i = 0; i < nails.Count; i++)
            set.items[i] = nails[i];
        set.count = nails.Count;
        return set;
    }

    // A private copy: what the copy changes never reaches this set. The base labels are copied too, so the copy
    // reports the same label changes this set would.
    internal NailSet Clone()
    {
        lock (sync)
        {
            var copy = new NailSet(count);
            Buffer.MemoryCopy(items, copy.items, (long)copy.capacity * sizeof(Native.LoomoraNail),
                              (long)count * sizeof(Native.LoomoraNail));
            copy.count = count;
            foreach (KeyValuePair<uint, string> pair in labels)
                copy.labels[pair.Key] = pair.Value;
            copy.baseLabels = new Dictionary<uint, string>(baseLabels);
            copy.NailsChanged = NailsChanged;
            copy.NailRemoved = NailRemoved;
            return copy;
        }
    }

    // Rows first .. first + rows - 1, or null when the set was disposed or the range is outside it.
    internal NailRow[]? ReadRows(int first, int rows)
    {
        lock (sync)
        {
            if (disposed || first < 0 || rows < 0 || first + rows > count)
                return null;
            var result = new NailRow[rows];
            for (int i = 0; i < rows; i++)
            {
                Native.LoomoraNail nail = items[first + i];
                labels.TryGetValue(nail.Id, out string? label);
                result[i] = new NailRow(first + i, nail.Id, nail.X, nail.Y, label ?? string.Empty);
            }
            return result;
        }
    }

    // Up to `limit` points (x, y in mm), evenly spread over the set, for a preview.
    internal List<(double X, double Y)> Sample(int limit)
    {
        var points = new List<(double X, double Y)>();
        lock (sync)
        {
            if (disposed || count == 0 || limit <= 0)
                return points;
            int stride = Math.Max(1, (count + limit - 1) / limit);
            for (int i = 0; i < count; i += stride)
                points.Add((items[i].X, items[i].Y));
        }
        return points;
    }

    // The labels that differ from the ones read with the set, for the nails that are in it: (id, text), with
    // an empty text for a label that was cleared.
    internal List<(uint Id, string Label)> LabelChanges()
    {
        var changes = new List<(uint Id, string Label)>();
        lock (sync)
        {
            for (int i = 0; i < count; i++)
            {
                uint id = items[i].Id;
                labels.TryGetValue(id, out string? now);
                baseLabels.TryGetValue(id, out string? before);
                if ((now ?? string.Empty) != (before ?? string.Empty))
                    changes.Add((id, now ?? string.Empty));
            }
        }
        return changes;
    }

    // Marks the set as the state of the project: nothing is changed any more.
    internal void MarkCommitted()
    {
        lock (sync)
        {
            baseLabels = new Dictionary<uint, string>(labels);
            NailsChanged = false;
            NailRemoved = false;
        }
    }

    // The nails for a backend call. The pointer is valid until the set is edited or disposed: call on the
    // thread that edits the set.
    internal Native.LoomoraNail* Pointer => items;

    public void Dispose()
    {
        Free();
        GC.SuppressFinalize(this);
    }

    private void Free()
    {
        lock (sync)
        {
            if (disposed)
                return;
            disposed = true;
            NativeMemory.Free(items);
            items = null;
            count = 0;
        }
    }

    private static string ReadReaderLabel(nint reader, uint layout, uint nailId)
    {
        long needed = Native.LayoutNailLabel(reader, layout, nailId, null, 0);
        if (needed <= 0)
            return string.Empty;
        var bytes = new byte[needed];
        fixed (byte* pointer = bytes)
        {
            long written = Native.LayoutNailLabel(reader, layout, nailId, pointer, (nuint)bytes.Length);
            return written == needed ? Encoding.UTF8.GetString(bytes) : string.Empty;
        }
    }

    private static string ReadListLabel(nint list, int index)
    {
        long needed = Native.NailListLabel(list, (ulong)index, null, 0);
        if (needed <= 0)
            return string.Empty;
        var bytes = new byte[needed];
        fixed (byte* pointer = bytes)
        {
            long written = Native.NailListLabel(list, (ulong)index, pointer, (nuint)bytes.Length);
            return written == needed ? Encoding.UTF8.GetString(bytes) : string.Empty;
        }
    }
}
