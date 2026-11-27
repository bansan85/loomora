// The nails of one layout as the nail layouts page edits them. The nails stay in unmanaged memory, 88 bytes each
// in the layout of loomora_nail, so that the whole set can be handed to loomora_editor_replace_layout_nails
// without a copy; the page never holds one object per nail: a list shows them through a BlockSource, which asks
// for a block of rows at a time (NailEditRow, research D14). The labels are the few text values the backend
// keeps next to the nails (at most 64 bytes each), held by nail identifier.
//
// A set is read from the reader (the layout as it was opened or saved), from an import result, or cloned from a
// set the session staged. The page edits its own copy: nothing reaches the project until the page commits it.
// Reads of rows run on worker threads (the BlockSource) while edits run on the UI thread, so both take `sync`.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace Loomora.WinUI.Session;

// A nail as a list shows it and edits it. Index is the position in the set the row was read from; a placeholder
// has no data yet. The X, Y and Label setters write through to the set, which is how a nail is moved or relabelled.
internal sealed class NailEditRow : IBlockRow
{
    private readonly NailSet? owner;
    private double x;
    private double y;
    private string label;

    internal NailEditRow(NailSet? owner, int index, uint id, double x, double y, string label, bool isLoaded,
                         bool isEditable, string editHelp = "")
    {
        this.owner = owner;
        Index = index;
        Id = id;
        this.x = x;
        this.y = y;
        this.label = label;
        IsLoaded = isLoaded;
        IsEditable = isEditable && isLoaded;
        EditHelp = IsEditable ? string.Empty : editHelp;
    }

    public int Index { get; }
    public uint Id { get; }
    public bool IsLoaded { get; }
    public bool IsEditable { get; }

    // The help text of the row's controls: the reason the row cannot be edited (a light project), else none.
    public string EditHelp { get; }

    public string IdText => IsLoaded ? Id.ToString(CultureInfo.InvariantCulture) : "…";

    // The name a screen reader gives the row of the nail table (the peer of a row is named after ToString()).
    public override string ToString() => "Nail " + IdText;

    public double X
    {
        get => x;
        set
        {
            if (!IsEditable || double.IsNaN(value) || value == x)
                return;
            x = value;
            owner?.Move(this, x, y);
        }
    }

    public double Y
    {
        get => y;
        set
        {
            if (!IsEditable || double.IsNaN(value) || value == y)
                return;
            y = value;
            owner?.Move(this, x, y);
        }
    }

    public string Label
    {
        get => label;
        set
        {
            value ??= string.Empty;
            if (!IsEditable || value == label)
                return;
            label = value;
            owner?.SetLabel(Id, value);
        }
    }

    internal static NailEditRow Placeholder(int index) =>
        new NailEditRow(null, index, 0, 0, 0, string.Empty, false, false);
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

    // Raised on the thread that edited the set, after a nail was moved, added, removed or relabelled.
    internal event EventHandler? Edited;

    // True when a nail was added, removed or moved since the set was read or committed (a label alone is not
    // counted: it is set through its own call, which never has dependents).
    internal bool NailsChanged { get; private set; }

    // True when a nail was removed since the set was read or committed: the removal of a nail a run uses asks first (FR-015).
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

    // A private copy: edits of the copy never reach this set. The base labels are copied too, so the copy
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

    // Rows first .. first + count - 1, or null when the set was disposed or the range is outside it.
    internal NailEditRow[]? ReadRows(int first, int rows, bool editable, string editHelp = "")
    {
        lock (sync)
        {
            if (disposed || first < 0 || rows < 0 || first + rows > count)
                return null;
            var result = new NailEditRow[rows];
            for (int i = 0; i < rows; i++)
            {
                Native.LoomoraNail nail = items[first + i];
                labels.TryGetValue(nail.Id, out string? label);
                result[i] = new NailEditRow(this, first + i, nail.Id, nail.X, nail.Y, label ?? string.Empty, true,
                                            editable, editHelp);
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

    // The identifier a new nail gets: one more than the largest in the set, or the smallest unused one when the
    // largest is the last possible identifier.
    internal uint NextId()
    {
        lock (sync)
        {
            uint max = 0;
            var used = new HashSet<uint>();
            for (int i = 0; i < count; i++)
            {
                used.Add(items[i].Id);
                if (items[i].Id > max)
                    max = items[i].Id;
            }
            if (count == 0)
                return 0;
            if (max < uint.MaxValue)
                return max + 1;
            uint candidate = 0;
            while (used.Contains(candidate))
                candidate++;
            return candidate;
        }
    }

    // Adds a nail at the end.
    internal void Add(uint id, double x, double y, double diameter, uint kind)
    {
        lock (sync)
        {
            if (disposed)
                return;
            if (count == capacity)
            {
                int grown = capacity > int.MaxValue / 2 ? int.MaxValue : capacity * 2;
                items = (Native.LoomoraNail*)NativeMemory.Realloc(items, (nuint)grown * (nuint)sizeof(Native.LoomoraNail));
                capacity = grown;
            }
            Native.LoomoraNail nail = default;
            nail.Id = id;
            nail.Kind = kind;
            nail.X = x;
            nail.Y = y;
            nail.Diameter = diameter;
            items[count++] = nail;
            NailsChanged = true;
        }
        Edited?.Invoke(this, EventArgs.Empty);
    }

    // Removes the nail the row shows (and its label).
    internal bool Remove(NailEditRow row)
    {
        lock (sync)
        {
            int at = Find(row);
            if (at < 0)
                return false;
            for (int i = at + 1; i < count; i++)
                items[i - 1] = items[i];
            count--;
            labels.Remove(row.Id);
            NailsChanged = true;
            NailRemoved = true;
        }
        Edited?.Invoke(this, EventArgs.Empty);
        return true;
    }

    internal void Move(NailEditRow row, double x, double y)
    {
        lock (sync)
        {
            int at = Find(row);
            if (at < 0)
                return;
            items[at].X = x;
            items[at].Y = y;
            NailsChanged = true;
        }
        Edited?.Invoke(this, EventArgs.Empty);
    }

    internal void SetLabel(uint id, string label)
    {
        lock (sync)
        {
            if (label.Length == 0)
                labels.Remove(id);
            else
                labels[id] = label;
        }
        Edited?.Invoke(this, EventArgs.Empty);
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

    // The position of the row's nail: where the row was read, else by its identifier (the set changed since).
    private int Find(NailEditRow row)
    {
        if (row.Index >= 0 && row.Index < count && items[row.Index].Id == row.Id)
            return row.Index;
        for (int i = 0; i < count; i++)
            if (items[i].Id == row.Id)
                return i;
        return -1;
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
