// The incremental data source of the long lists (research D14): a project can hold 100,000 nails and a
// result 5,000,000 steps, so a list never gets all its rows. BlockSource is an IList that a ListView binds to
// as its ItemsSource. It reports the total from the reader, and reads fixed-size blocks of rows on a worker
// thread through the reader range functions (loomora_layout_read_nails, loomora_result_read_steps) only
// when a row near the visible range is needed. It keeps only the blocks around the visible range (the
// ListView tells it the range through IItemsRangeInfo) and drops the others, so the memory is bounded
// whatever the total. A row whose block has not arrived is a placeholder; when the block arrives, the rows
// that are shown are replaced by the real ones. Nothing here copies all the rows: CopyTo is refused and the
// enumerator reads one row at a time.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Collections.Specialized;
using System.Globalization;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Xaml.Data;

namespace Loomora.WinUI.Session;

// A row of a block source: it knows its position in the list.
internal interface IBlockRow
{
    int Index { get; }
}

internal sealed class BlockSource<T> : IList, INotifyCollectionChanged, IItemsRangeInfo where T : class, IBlockRow
{
    // Rows per block: one range call reads this many (the last block of a list may have fewer).
    internal const int DefaultBlockSize = 512;

    // The most blocks kept when the list gives no visible range (a source used outside a ListView).
    private const int MaxKeptBlocks = 16;

    private readonly int total;
    private readonly int blockSize;
    private readonly Func<int, int, T[]?> readBlock;
    private readonly Func<int, T> placeholder;
    private readonly Func<bool>? isStale;

    // Used on the UI thread only (the indexer, RangesChanged and the end of a load all run there).
    private readonly Dictionary<int, T[]> blocks = new Dictionary<int, T[]>();
    private readonly HashSet<int> loading = new HashSet<int>();
    private readonly HashSet<int> failed = new HashSet<int>();
    private (int First, int Last)[] tracked = Array.Empty<(int, int)>();
    private bool rangesKnown;
    private bool disposed;
    private int generation;

    // The blocks worth reading, read by the worker to skip a block the person has already scrolled past.
    private int windowFirst;
    private int windowLast;

    // total is the row count given by the reader; readBlock(first, count) runs on a worker thread and
    // returns exactly count rows, or null when the read failed (for example the reader was closed);
    // placeholder(index) makes the row shown until its block arrives; isStale tells that the reader the
    // rows come from is no longer the current one (a save replaces it): the page then builds a new source.
    internal BlockSource(int total, int blockSize, Func<int, int, T[]?> readBlock, Func<int, T> placeholder,
                         Func<bool>? isStale = null)
    {
        if (blockSize <= 0)
            throw new ArgumentOutOfRangeException(nameof(blockSize));
        this.total = Math.Max(0, total);
        this.blockSize = blockSize;
        this.readBlock = readBlock;
        this.placeholder = placeholder;
        this.isStale = isStale;
        windowLast = 1;
    }

    public event NotifyCollectionChangedEventHandler? CollectionChanged;

    public int Count => total;

    // True when the reader these rows come from was closed or replaced: the rows left are placeholders.
    public bool IsStale => isStale?.Invoke() ?? false;

    // The blocks held right now (a bound on the rows in managed memory is this times the block size).
    internal int LoadedBlockCount => blocks.Count;

    public bool IsFixedSize => true;
    public bool IsReadOnly => true;
    public bool IsSynchronized => false;
    public object SyncRoot => this;

    public object? this[int index]
    {
        get
        {
            if (index < 0 || index >= total)
                throw new ArgumentOutOfRangeException(nameof(index));
            int block = index / blockSize;
            if (blocks.TryGetValue(block, out T[]? rows))
                return rows[index - block * blockSize];
            if (!rangesKnown)
            {
                windowFirst = Math.Max(0, block - 1);
                windowLast = block + 1;
            }
            Request(block);
            return placeholder(index);
        }
        set => throw new NotSupportedException("The rows of a block source are read only.");
    }

    // The ListView calls this when the visible range or the realised range changes: the blocks that
    // hold the visible rows and one on each side are kept and read when missing, the others are dropped.
    public void RangesChanged(ItemIndexRange visibleRange, IReadOnlyList<ItemIndexRange> trackedItems)
    {
        if (disposed || total == 0)
            return;
        rangesKnown = true;
        var ranges = new (int First, int Last)[trackedItems.Count];
        for (int i = 0; i < ranges.Length; i++)
            ranges[i] = (trackedItems[i].FirstIndex, trackedItems[i].LastIndex);
        tracked = ranges;

        int lastBlock = (total - 1) / blockSize;
        int first = Math.Clamp(visibleRange.FirstIndex / blockSize - 1, 0, lastBlock);
        int last = Math.Clamp(visibleRange.LastIndex / blockSize + 1, 0, lastBlock);
        windowFirst = first;
        windowLast = last;

        List<int>? outside = null;
        foreach (int block in blocks.Keys)
            if (block < first || block > last)
                (outside ??= new List<int>()).Add(block);
        if (outside != null)
            foreach (int block in outside)
                blocks.Remove(block);

        // The visible blocks first, then their neighbours.
        int visibleFirst = Math.Clamp(visibleRange.FirstIndex / blockSize, 0, lastBlock);
        int visibleLast = Math.Clamp(visibleRange.LastIndex / blockSize, 0, lastBlock);
        for (int block = visibleFirst; block <= visibleLast; block++)
            Request(block);
        for (int block = first; block <= last; block++)
            Request(block);
    }

    // Releases the rows and ends the loads in progress (their result is dropped). The ListView calls it
    // when it stops using the source; a page calls it when it replaces the source.
    public void Dispose()
    {
        disposed = true;
        generation++;
        blocks.Clear();
        loading.Clear();
        failed.Clear();
        tracked = Array.Empty<(int, int)>();
    }

    public int IndexOf(object? value) =>
        value is T row && row.Index >= 0 && row.Index < total ? row.Index : -1;

    public bool Contains(object? value) => IndexOf(value) >= 0;

    // Reads one row at a time, as the indexer does: never the whole list at once.
    public IEnumerator GetEnumerator()
    {
        for (int i = 0; i < total; i++)
            yield return this[i]!;
    }

    public void CopyTo(Array array, int index) =>
        throw new NotSupportedException("A block source never copies all its rows.");

    public int Add(object? value) => throw new NotSupportedException("The rows of a block source are read only.");
    public void Clear() => throw new NotSupportedException("The rows of a block source are read only.");
    public void Insert(int index, object? value) => throw new NotSupportedException("The rows of a block source are read only.");
    public void Remove(object? value) => throw new NotSupportedException("The rows of a block source are read only.");
    public void RemoveAt(int index) => throw new NotSupportedException("The rows of a block source are read only.");

    // Starts reading a block unless it is there, being read, or already failed.
    private void Request(int block)
    {
        if (disposed || blocks.ContainsKey(block) || loading.Contains(block) || failed.Contains(block))
            return;
        loading.Add(block);
        _ = LoadAsync(block, generation);
    }

    private bool IsWanted(int block) => block >= Volatile.Read(ref windowFirst) && block <= Volatile.Read(ref windowLast);

    private async Task LoadAsync(int block, int loadGeneration)
    {
        int first = block * blockSize;
        int count = Math.Min(blockSize, total - first);
        bool skipped = false;
        T[]? rows = null;
        try
        {
            rows = await Task.Run(() =>
            {
                if (!IsWanted(block))
                {
                    skipped = true;
                    return null;
                }
                return readBlock(first, count);
            });
        }
        catch (Exception)
        {
            rows = null; // a failed read leaves the placeholders, it never reaches the UI as an exception
        }
        if (loadGeneration != generation)
            return; // disposed meanwhile: the source was cleared
        loading.Remove(block);
        if (skipped)
            return; // scrolled past: the block is requested again if it becomes visible
        if (rows == null || rows.Length != count)
        {
            failed.Add(block);
            return;
        }
        blocks[block] = rows;
        TrimFarBlocks();
        RaiseLoaded(block, first, count);
    }

    // A source with no visible range keeps a bounded number of blocks: the ones nearest the window.
    private void TrimFarBlocks()
    {
        while (blocks.Count > MaxKeptBlocks)
        {
            int center = (windowFirst + windowLast) / 2;
            int farthest = -1;
            int distance = -1;
            foreach (int block in blocks.Keys)
            {
                int d = Math.Abs(block - center);
                if (d > distance)
                {
                    distance = d;
                    farthest = block;
                }
            }
            blocks.Remove(farthest);
        }
    }

    // The shown rows of the block become the real rows (the others get them when they are realised).
    private void RaiseLoaded(int block, int first, int count)
    {
        NotifyCollectionChangedEventHandler? handler = CollectionChanged;
        if (handler == null)
            return;
        T[] rows = blocks[block];
        for (int i = 0; i < count; i++)
        {
            int index = first + i;
            if (rangesKnown && !IsTracked(index))
                continue;
            handler(this, new NotifyCollectionChangedEventArgs(NotifyCollectionChangedAction.Replace, rows[i],
                                                               placeholder(index), index));
        }
    }

    private bool IsTracked(int index)
    {
        foreach ((int first, int last) in tracked)
            if (index >= first && index <= last)
                return true;
        return false;
    }
}

// A nail as a list shows it. Index is the position in the layout (from 0); a placeholder has no data yet.
internal sealed class NailBlockRow : IBlockRow
{
    internal NailBlockRow(int index, uint id, double x, double y, string label, bool isLoaded)
    {
        Index = index;
        Id = id;
        X = x;
        Y = y;
        Label = label;
        IsLoaded = isLoaded;
    }

    public int Index { get; }
    public uint Id { get; }
    public double X { get; }
    public double Y { get; }
    public string Label { get; }
    public bool IsLoaded { get; }

    public string IdText => IsLoaded ? Id.ToString(CultureInfo.InvariantCulture) : "…";
    public string XText => IsLoaded ? X.ToString("0.##", CultureInfo.InvariantCulture) : "…";
    public string YText => IsLoaded ? Y.ToString("0.##", CultureInfo.InvariantCulture) : "…";

    internal static NailBlockRow Placeholder(int index) => new NailBlockRow(index, 0, 0, 0, string.Empty, false);
}

// A step of a result as a list shows it. Number counts from 1; a placeholder has no data yet.
internal sealed class StepBlockRow : IBlockRow
{
    internal StepBlockRow(int index, uint nail, uint spoolIndex, byte rotation, byte type, byte level, bool isLoaded)
    {
        Index = index;
        Nail = nail;
        SpoolIndex = spoolIndex;
        Rotation = rotation == 0 ? "CW" : "CCW";
        Type = type == 1 ? "start" : type == 2 ? "end" : "segment";
        Level = level;
        IsLoaded = isLoaded;
    }

    public int Index { get; }
    public int Number => Index + 1;
    public uint Nail { get; }
    public uint SpoolIndex { get; }
    public string Rotation { get; }
    public string Type { get; }
    public byte Level { get; }
    public bool IsLoaded { get; }

    public string Summary => IsLoaded
        ? "Nail " + Nail.ToString(CultureInfo.InvariantCulture) + ", " + Rotation + ", " + Type
        : "…";

    internal static StepBlockRow Placeholder(int index) => new StepBlockRow(index, 0, 0, 0, 0, 0, false);
}

// Makes the block sources of a project read through the reader of the session. Counts and ranges are read
// on a worker thread; a read holds ReaderLock, which the session also takes to close a reader, so that a
// block is never read from a handle that is being closed.
internal static class BlockSources
{
    internal static readonly object ReaderLock = new object();

    // The nails of a layout, or null when there is no reader or the layout is not found.
    internal static async Task<BlockSource<NailBlockRow>?> OpenNailsAsync(ProjectSession session, uint layout,
                                                                          int blockSize = BlockSource<NailBlockRow>.DefaultBlockSize)
    {
        nint handle = session.ReaderHandle;
        if (handle == 0)
            return null;
        long total = await Task.Run(() =>
        {
            lock (ReaderLock)
                return session.ReaderHandle == handle ? Native.LayoutNailCount(handle, layout) : -1;
        });
        if (total < 0)
            return null;
        return new BlockSource<NailBlockRow>(
            (int)Math.Min(total, int.MaxValue), blockSize,
            (first, count) => ReadNails(session, handle, layout, first, count),
            NailBlockRow.Placeholder,
            () => session.ReaderHandle != handle);
    }

    // The steps of a result, or null when there is no reader or the result is not found.
    internal static async Task<BlockSource<StepBlockRow>?> OpenStepsAsync(ProjectSession session, uint result,
                                                                          int blockSize = BlockSource<StepBlockRow>.DefaultBlockSize)
    {
        nint handle = session.ReaderHandle;
        if (handle == 0)
            return null;
        long total = await Task.Run(() =>
        {
            lock (ReaderLock)
                return session.ReaderHandle == handle ? Native.ResultStepCount(handle, result) : -1;
        });
        if (total < 0)
            return null;
        return new BlockSource<StepBlockRow>(
            (int)Math.Min(total, int.MaxValue), blockSize,
            (first, count) => ReadSteps(session, handle, result, first, count),
            StepBlockRow.Placeholder,
            () => session.ReaderHandle != handle);
    }

    private static unsafe NailBlockRow[]? ReadNails(ProjectSession session, nint handle, uint layout, int first, int count)
    {
        var raw = new Native.LoomoraNail[count];
        lock (ReaderLock)
        {
            if (session.ReaderHandle != handle)
                return null;
            long written;
            fixed (Native.LoomoraNail* pointer = raw)
                written = Native.LayoutReadNails(handle, layout, (ulong)first, (nuint)count, pointer);
            if (written != count)
                return null;
            var rows = new NailBlockRow[count];
            for (int i = 0; i < count; i++)
            {
                Native.LoomoraNail nail = raw[i];
                string label = (nail.Flags & 2) != 0 ? ReadLabel(handle, layout, nail.Id) : string.Empty;
                rows[i] = new NailBlockRow(first + i, nail.Id, nail.X, nail.Y, label, true);
            }
            return rows;
        }
    }

    private static unsafe StepBlockRow[]? ReadSteps(ProjectSession session, nint handle, uint result, int first, int count)
    {
        var raw = new Native.LoomoraStep[count];
        lock (ReaderLock)
        {
            if (session.ReaderHandle != handle)
                return null;
            long written;
            fixed (Native.LoomoraStep* pointer = raw)
                written = Native.ResultReadSteps(handle, result, (ulong)first, (nuint)count, pointer);
            if (written != count)
                return null;
        }
        var rows = new StepBlockRow[count];
        for (int i = 0; i < count; i++)
        {
            Native.LoomoraStep step = raw[i];
            rows[i] = new StepBlockRow(first + i, step.Nail, step.SpoolIndex, step.Rotation, step.Type, step.Level, true);
        }
        return rows;
    }

    // The label of a nail that has one (flag bit 1): the size first, then the bytes. Called under ReaderLock.
    internal static unsafe string ReadLabel(nint handle, uint layout, uint nailId)
    {
        long needed = Native.LayoutNailLabel(handle, layout, nailId, null, 0);
        if (needed <= 0)
            return string.Empty;
        var bytes = new byte[needed];
        fixed (byte* pointer = bytes)
        {
            long written = Native.LayoutNailLabel(handle, layout, nailId, pointer, (nuint)bytes.Length);
            return written == needed ? Encoding.UTF8.GetString(bytes) : string.Empty;
        }
    }
}
