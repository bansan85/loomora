// The project as the editor holds it now, for the reads that only a reader serves. The path computation reads compute.json,
// the nails of the layouts and the images of the project through a reader, and the reader shows the file as it was last
// opened or saved. While the project has changes that are not saved (IsDirty), a copy of the editor is therefore saved into
// memory (loomora_editor_save_stream) and opened from there (loomora_project_open_memory) for the call. Nothing is written
// to a file. The copy is kept while the project does not change, and it is freed when no call uses it any more.
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

internal sealed partial class ProjectSession
{
    // LOOMORA_SAVE_STORE_ALL: the entries are stored, not compressed (the copy is read back at once, once).
    private const uint SaveStoreAll = 1;

    private readonly object workingGate = new object();

    // One copy at a time: a call that finds no copy waits for the one being made, then uses it.
    private readonly SemaphoreSlim workingCopyGate = new SemaphoreSlim(1, 1);

    private int editVersion; // changes with every edit of the editor and with every replacement of its handles
    private WorkingCopy? working; // the copy made for the current version, or null

    // A reader of the project as it stands, held by one call: Dispose gives it back, and the handle must not be used after.
    internal sealed class ReaderLease : IDisposable
    {
        private readonly ProjectSession owner;
        private readonly WorkingCopy? copy;
        private bool disposed;

        internal ReaderLease(ProjectSession owner, nint handle, WorkingCopy? copy)
        {
            this.owner = owner;
            this.copy = copy;
            Handle = handle;
        }

        internal nint Handle { get; }

        public void Dispose()
        {
            if (disposed)
                return;
            disposed = true;
            owner.ReleaseWorkingCopy(copy);
        }
    }

    // Leases a reader of the project as it stands now: the saved file's reader when the project has no change that is not saved,
    // else a copy of the editor. The second item gives the reason when no reader can be leased (a null lease).
    public async Task<(ReaderLease? Lease, string? Refusal)> LeaseReaderAsync()
    {
        if (!HasProject)
            return (null, "There is no project.");
        if (!IsDirty)
        {
            if (reader == 0)
                return (null, "The project has no saved file to read.");
            return (new ReaderLease(this, reader, null), null);
        }

        await workingCopyGate.WaitAsync();
        try
        {
            return await LeaseCopyAsync();
        }
        finally
        {
            workingCopyGate.Release();
        }
    }

    private async Task<(ReaderLease? Lease, string? Refusal)> LeaseCopyAsync()
    {
        lock (workingGate)
        {
            if (working != null && working.Version == editVersion && working.Editor == editor)
            {
                working.Uses++;
                return (new ReaderLease(this, working.Reader, working), null);
            }
        }
        if (busy || State == SessionState.Saving || State == SessionState.Closing)
            return (null, "Another operation is in progress.");

        // The editor is not edited while its copy is made (busy): an edit is refused until the copy is done.
        busy = true;
        RaiseChanged();
        int version = editVersion;
        nint editorHandle = editor;
        string modifiedAt = Clock.UtcTimestamp();
        CopyOutcome copy;
        try
        {
            copy = await RunWorker(() => CopyEditor(editorHandle, modifiedAt), code => CopyOutcome.Failed(code));
        }
        finally
        {
            busy = false;
            RaiseChanged();
        }
        if (copy.Reader == 0)
            return (null, copy.Refusal);

        lock (workingGate)
        {
            if (version != editVersion)
            {
                new WorkingCopy(copy.Reader, copy.Archive, editorHandle, version).Free();
                return (null, "The project changed while it was read. Try again.");
            }
            var made = new WorkingCopy(copy.Reader, copy.Archive, editorHandle, version) { Uses = 1 };
            working = made;
            return (new ReaderLease(this, made.Reader, made), null);
        }
    }

    // The editor changed, or its handles were replaced: the copy kept for the reads no longer shows the project. It is freed
    // now, or when the last call using it gives it back.
    private void RetireWorkingCopy()
    {
        lock (workingGate)
        {
            editVersion++;
            if (working == null)
                return;
            working.Retired = true;
            if (working.Uses == 0)
                working.Free();
            working = null;
        }
    }

    private void ReleaseWorkingCopy(WorkingCopy? copy)
    {
        if (copy == null)
            return;
        lock (workingGate)
        {
            copy.Uses--;
            if (copy.Retired && copy.Uses == 0)
                copy.Free();
        }
    }

    // Saves the editor's project into memory and opens the bytes. Runs on a worker thread; the editor is only read. On failure
    // the reader is 0 and the refusal gives the first reason the backend wrote (the validation of the save, or the code).
    private static CopyOutcome CopyEditor(nint editorHandle, string modifiedAt)
    {
        using var bytes = new MemoryStream();
        var sink = new MemorySink(bytes);
        int rc = Native.EditorSaveStream(editorHandle, modifiedAt, SaveStoreAll, sink.Callback, out nint saveReport);
        List<SessionIssue> saveIssues = ProjectBackend.TakeReport(saveReport);
        if (rc != 0)
            return CopyOutcome.Failed(rc, saveIssues);

        // The memory variant of the backend does not copy the buffer: it is pinned until the reader is closed (WorkingCopy.Free).
        GCHandle archive = GCHandle.Alloc(bytes.GetBuffer(), GCHandleType.Pinned);
        int openRc = OpenPinned(archive, (int)bytes.Length, out nint project, out nint openReport);
        List<SessionIssue> openIssues = ProjectBackend.TakeReport(openReport);
        if (openRc != 0 || project == 0)
        {
            archive.Free();
            return CopyOutcome.Failed(openRc, openIssues);
        }
        return new CopyOutcome(project, archive, null);
    }

    private static unsafe int OpenPinned(GCHandle archive, int length, out nint project, out nint report) =>
        Native.ProjectOpenMemory((byte*)archive.AddrOfPinnedObject(), (nuint)length, 0, 0, out project, out report);

    // The copy of the editor kept for the reads: its reader and the buffer the reader points to, the editor and the version it
    // was made from, and the calls that use it.
    internal sealed class WorkingCopy
    {
        internal WorkingCopy(nint reader, GCHandle archive, nint editor, int version)
        {
            Reader = reader;
            Archive = archive;
            Editor = editor;
            Version = version;
        }

        internal nint Reader { get; }

        internal GCHandle Archive { get; }

        internal nint Editor { get; }

        internal int Version { get; }

        internal int Uses { get; set; }

        internal bool Retired { get; set; }

        // The reader is closed before its buffer is released: the reader points to the buffer.
        internal void Free()
        {
            ProjectBackend.CloseReader(Reader);
            Archive.Free();
        }
    }

    private sealed record CopyOutcome(nint Reader, GCHandle Archive, string? Refusal)
    {
        internal static CopyOutcome Failed(int code, List<SessionIssue>? issues = null)
        {
            string reason = issues is { Count: > 0 } ? issues[0].Message : CodeText(code);
            return new CopyOutcome(0, default, "The project cannot be read as it stands: " + reason);
        }
    }

    // loomora_sink_fn over a MemoryStream: the archive's pieces, in order. A write error returns 1, which stops the backend
    // (the save then fails, and the refusal says so).
    private sealed unsafe class MemorySink
    {
        private readonly MemoryStream stream;

        internal MemorySink(MemoryStream stream)
        {
            this.stream = stream;
            Callback = Invoke;
        }

        internal Native.SinkCallback Callback { get; }

        private int Invoke(nint user, byte* data, nuint length)
        {
            try
            {
                stream.Write(new ReadOnlySpan<byte>(data, checked((int)length)));
                return 0;
            }
            catch (Exception)
            {
                return 1; // never let an exception cross into native code
            }
        }
    }
}
