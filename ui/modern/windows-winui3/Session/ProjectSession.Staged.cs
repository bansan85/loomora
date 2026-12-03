// What the editor holds and the reader does not show yet. The reader shows the file as it was last opened or
// saved; an entry set through the editor (compute.json) cannot be read back from it, so the
// session keeps the staged bytes until the next save or until the handles are replaced. HandleGeneration
// changes at the same moments, so a page that caches something read from the editor can tell that the cache
// no longer matches (a new, opened or saved project).
using System;
using System.Collections.Generic;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

internal sealed partial class ProjectSession
{
    private readonly Dictionary<string, byte[]?> stagedEntries = new Dictionary<string, byte[]?>();
    // The thumbnails (PNG) of the images added or changed in this session: the reader cannot show them before the save.
    private readonly Dictionary<uint, byte[]> stagedImageThumbnails = new Dictionary<uint, byte[]>();
    // The source files of the images added in this session: the reader cannot decode them before the save.
    private readonly Dictionary<uint, byte[]> stagedImageSources = new Dictionary<uint, byte[]>();
    // The nails of the layouts changed in this session (a layout saved or added, the nails of a run): the reader still
    // shows the saved file. Held by the session, not by a store, so every store of it reads the same nails.
    private readonly Dictionary<uint, NailSet> stagedNails = new Dictionary<uint, NailSet>();
    private int handleGeneration;
    private int nailsGeneration;
    // The official archive entry of the compute parameters (ADR 0029).
    private const string ComputeEntryName = "compute.json";

    // Changes whenever the reader or the editor is replaced (New, Open, Close, a successful Save).
    public int HandleGeneration => handleGeneration;

    // Changes whenever the staged nails of a layout change (a run or a save stored them, a removal dropped them): a page
    // that shows the nails of a layout tells from it that its copy no longer matches the project.
    public int NailsGeneration => nailsGeneration;

    private void ResetStaged()
    {
        RetireWorkingCopy();
        stagedEntries.Clear();
        stagedImageThumbnails.Clear();
        stagedImageSources.Clear();
        foreach (NailSet set in stagedNails.Values)
            set.Dispose();
        stagedNails.Clear();
        handleGeneration++;
        nailsGeneration++;
    }

    // Keeps a copy of the nails of a layout that this session changed, until the next save.
    internal void StageNails(uint layout, NailSet nails)
    {
        DropNails(layout);
        stagedNails[layout] = nails.Clone();
        nailsGeneration++;
    }

    // The staged nails of a layout, or null when this session did not change them. The caller clones them to edit.
    internal NailSet? StagedNailsOf(uint layout) => stagedNails.TryGetValue(layout, out NailSet? set) ? set : null;

    internal void DropNails(uint layout)
    {
        if (stagedNails.Remove(layout, out NailSet? old))
        {
            old.Dispose();
            nailsGeneration++;
        }
    }

    // Keeps the thumbnail of an image that the editor holds and the reader does not show yet, until the next save.
    public void StageImageThumbnail(uint id, byte[] png) => stagedImageThumbnails[id] = png;

    // Keeps the source file (the bytes as imported) of an image that the editor holds and the reader does not show
    // yet, until the next save. The editor cannot give these bytes back, so the page that imports the image stages them.
    public void StageImageSource(uint id, byte[] source) => stagedImageSources[id] = source;

    // The thumbnail (PNG) of an image of the project: the one staged in this session, else the entry of the saved
    // file; null when there is none to read.
    public byte[]? ImageThumbnail(uint id) => ImageEntry(id, "thumbnail");

    // The source file of an image of the project: the one staged in this session, else the entry of the saved file;
    // null when there is none to read (an image added in this session and not staged, or not saved yet).
    public byte[]? ImageSource(uint id) => ImageEntry(id, "source");

    private byte[]? ImageEntry(uint id, string member)
    {
        Dictionary<uint, byte[]> staged = member == "source" ? stagedImageSources : stagedImageThumbnails;
        if (staged.TryGetValue(id, out byte[]? bytes))
            return bytes;
        nint handle = reader;
        if (handle == 0)
            return null;
        lock (BlockSources.ReaderLock)
            return reader == handle ? ExtensionBackend.ReadImageEntry(handle, id, member) : null;
    }

    // The thumbnail of the first image of the project (the one that stands for the project in the recent list).
    public byte[]? FirstImageThumbnail()
    {
        IReadOnlyList<uint> images = Items(Native.KindImage);
        return images.Count == 0 ? null : ImageThumbnail(images[0]);
    }

    // The bytes of an archive entry as the project holds them now: the staged value when one was set in this
    // session (null when it was removed), else the entry of the reader, else null (absent).
    public byte[]? ReadEntry(string name)
    {
        if (stagedEntries.TryGetValue(name, out byte[]? staged))
            return staged;
        return ExtensionBackend.ReadEntry(reader, name);
    }

    // ReadEntry with the read of the reader on a worker thread (under ReaderLock, which a reader close also takes),
    // so that a large entry never blocks the UI thread. A staged value is returned at once. Null when the reader
    // was replaced or closed meanwhile.
    public Task<byte[]?> ReadEntryAsync(string name)
    {
        if (stagedEntries.TryGetValue(name, out byte[]? staged))
            return Task.FromResult(staged);
        nint handle = reader;
        if (handle == 0)
            return Task.FromResult<byte[]?>(null);
        return Task.Run(() =>
        {
            lock (BlockSources.ReaderLock)
                return reader == handle ? ExtensionBackend.ReadEntry(handle, name) : null;
        });
    }

    // Sets (or, with null, removes) compute.json through the editor; the project becomes Dirty.
    public async Task<SessionResult> SetComputeAsync(byte[]? data)
    {
        SessionResult result = await EditAsync(handle => ExtensionBackend.SetCompute(handle, data));
        if (result.Succeeded)
            stagedEntries[ComputeEntryName] = data;
        return result;
    }

    // Checks the text of compute.json against the items of the editor (loomora_jobs_validate) without
    // staging anything. On success Normalised is the text to store; on a refusal Message names the field.
    public async Task<JobsCheck> CheckJobsAsync(string json)
    {
        SessionResult ensured = await EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new JobsCheck(false, null, ensured.Reason);
        return ExtensionBackend.ValidateJobs(editor, json);
    }
}

// The outcome of CheckJobsAsync.
internal sealed record JobsCheck(bool Succeeded, byte[]? Normalised, string Message);

internal static unsafe class ExtensionBackend
{
    // The archive entry named by a member of an image of the saved file ("thumbnail" or "source": an object whose
    // "entry" names the entry), read as bytes. Null when the image or the entry is missing.
    internal static byte[]? ReadImageEntry(nint reader, uint id, string member)
    {
        long needed = Native.ProjectItemJson(reader, Native.KindImage, id, null, 0);
        if (needed <= 0)
            return null;
        var json = new byte[needed];
        fixed (byte* pointer = json)
        {
            if (Native.ProjectItemJson(reader, Native.KindImage, id, pointer, (nuint)json.Length) != needed)
                return null;
        }
        try
        {
            using System.Text.Json.JsonDocument document = System.Text.Json.JsonDocument.Parse(json);
            if (document.RootElement.ValueKind == System.Text.Json.JsonValueKind.Object
                && document.RootElement.TryGetProperty(member, out System.Text.Json.JsonElement part)
                && part.ValueKind == System.Text.Json.JsonValueKind.Object
                && part.TryGetProperty("entry", out System.Text.Json.JsonElement entry)
                && entry.ValueKind == System.Text.Json.JsonValueKind.String
                && entry.GetString() is string name)
                return ReadEntry(reader, name);
        }
        catch (System.Text.Json.JsonException)
        {
            // an unreadable item has no thumbnail
        }
        return null;
    }

    internal static byte[]? ReadEntry(nint reader, string name)
    {
        if (reader == 0)
            return null;
        long size = Native.ProjectEntrySize(reader, name);
        if (size < 0)
            return null;
        var bytes = new byte[size];
        if (size == 0)
            return bytes;
        fixed (byte* pointer = bytes)
        {
            long read = Native.ProjectReadEntry(reader, name, 0, pointer, (nuint)bytes.Length);
            return read == size ? bytes : null;
        }
    }

    internal static int SetCompute(nint editor, byte[]? data)
    {
        if (data == null)
            return Native.EditorSetCompute(editor, null, 0);
        // A zero length array has no address to pin: an empty entry is stored through a one byte array.
        fixed (byte* pointer = data.Length > 0 ? data : new byte[1])
            return Native.EditorSetCompute(editor, pointer, (nuint)data.Length);
    }

    internal static JobsCheck ValidateJobs(nint editor, string json)
    {
        long needed = Native.JobsValidate(json, editor, null, 0, out nint report);
        List<SessionIssue> issues = ProjectBackend.TakeReport(report);
        if (needed < 0)
        {
            SessionIssue? first = issues.Find(i => i.IsError && i.Message.Length > 0);
            return new JobsCheck(false, null, first != null ? first.Message : ProjectSession.CodeText((int)needed));
        }
        var bytes = new byte[needed];
        fixed (byte* pointer = bytes.Length > 0 ? bytes : new byte[1])
        {
            long written = Native.JobsValidate(json, editor, pointer, (nuint)bytes.Length, out nint second);
            ProjectBackend.TakeReport(second);
            if (written != needed)
                return new JobsCheck(false, null, ProjectSession.CodeText(written < 0 ? (int)written : Native.ErrInternal));
        }
        return new JobsCheck(true, bytes, string.Empty);
    }
}
