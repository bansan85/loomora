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
    private int handleGeneration;
    // The official archive entry of the compute parameters (ADR 0029).
    private const string ComputeEntryName = "compute.json";

    // Changes whenever the reader or the editor is replaced (New, Open, Close, a successful Save).
    public int HandleGeneration => handleGeneration;

    private void ResetStaged()
    {
        stagedEntries.Clear();
        handleGeneration++;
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

    // Keeps the bytes of an entry the editor was given (the thumbnail of a picture) so that ReadEntry shows it before the
    // save; the next save reads it back from the file.
    public void StageEntry(string name, byte[] data) => stagedEntries[name] = data;

    // The thumbnail of a picture of the project (a PNG), or null when there is none to read.
    public Task<byte[]?> ImageThumbnailAsync(uint image) =>
        ReadEntryAsync("images/" + image.ToString(System.Globalization.CultureInfo.InvariantCulture) + "/thumb.png");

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
