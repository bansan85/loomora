// The manual instructions and the machine files of one result (loomora_export_instructions and
// loomora_export_machine, core/include/loomora_export.h), written to a file the person chose. The backend streams
// the bytes into a partial file next to the destination, and the destination is replaced only when the whole file
// is written. A cancelled or failed export removes the partial file: no file is written, and a file already at the
// destination stays intact. The export runs on a worker thread as the session operation, so the progress dialog
// shows its progress and its Cancel button. Source: docs/implementation/specs/004-winui3-functional-ui/tasks.md T082.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

internal sealed partial class ProjectSession
{
    private const string ResultFileLeftAsIs =
        "The open project is unchanged. No file was written, and a file already at that place was left intact.";

    // The manual instructions of result `result`: `format` is one of Native.Instructions* and `optionsJson` the JSON
    // object of its options ("{}" for the defaults).
    public Task<SessionResult> ExportInstructionsAsync(string path, uint result, int format, string optionsJson) =>
        WriteResultFileAsync(path, (project, sink, progress) =>
            Native.ExportInstructions(project, result, format, optionsJson, sink, 0, progress));

    // The machine file of result `result`: `format` is one of Native.Machine*, `optionsJson` as above.
    public Task<SessionResult> ExportMachineAsync(string path, uint result, int format, string optionsJson) =>
        WriteResultFileAsync(path, (project, sink, progress) =>
            Native.ExportMachine(project, result, format, optionsJson, sink, 0, progress));

    // Runs one backend call that writes a result file. `call` gets the saved project and the sink and progress
    // function pointers. The same refusals as the project export: busy, unsaved changes, or the file of the open
    // project as the destination.
    private async Task<SessionResult> WriteResultFileAsync(string path, Func<nint, nint, nint, int> call)
    {
        if (!HasProject)
            return Refused("There is no project to export.", ResultFileLeftAsIs);
        if (string.IsNullOrWhiteSpace(path))
            return Refused("No destination file was given.", ResultFileLeftAsIs);
        SessionResult? refused = RefuseWhenBusy(ResultFileLeftAsIs);
        if (refused != null)
            return refused;
        if (reader == 0 || IsDirty)
            return Refused("The project has changes that are not saved yet, and an export is made from the saved file. " +
                           "Save the project first.", ResultFileLeftAsIs);
        if (IsSameFile(path, Path))
            return Refused("The destination is the file of the open project. Choose another file.", ResultFileLeftAsIs);
        if (!TryPartialFileOf(path, out string partial))
            return Refused("The destination is not a valid file name. Choose another file.", ResultFileLeftAsIs);
        nint readerHandle = reader;
        busy = true;
        RaiseChanged();
        using var source = new CancellationTokenSource();
        BeginOperation("Exporting", path, source);
        try
        {
            ProjectBackend.Bridge bridge = MakeBridge(TrackProgress(null), source.Token);
            int code = await RunWorker(() => ResultFileBackend.Write(readerHandle, partial, bridge, call, source.Token),
                                       _ => Native.ErrInternal);
            if (code == 0)
            {
                try
                {
                    File.Move(partial, path, overwrite: true);
                    return SessionResult.Ok();
                }
                catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
                {
                    code = Native.ErrIo;
                }
            }
            DeleteQuietly(partial);
            if (code == Native.ErrIo && ProjectBackend.FolderMissing(path))
                code = ErrFolderNotFound;
            return Failure(code, null, ResultFileLeftAsIs);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // A hidden file in the folder of the destination (so that the final move is a rename), unique per export.
    private static bool TryPartialFileOf(string path, out string partial)
    {
        try
        {
            string full = System.IO.Path.GetFullPath(path);
            string folder = System.IO.Path.GetDirectoryName(full) ?? string.Empty;
            partial = System.IO.Path.Combine(folder, "." + System.IO.Path.GetFileName(full) + "." +
                                                     Guid.NewGuid().ToString("N") + ".partial");
            return true;
        }
        catch (Exception e) when (e is ArgumentException || e is NotSupportedException || e is IOException)
        {
            partial = string.Empty;
            return false;
        }
    }

    private static void DeleteQuietly(string path)
    {
        try
        {
            File.Delete(path);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // Nothing else can be done: the partial file stays hidden next to the destination.
        }
    }
}

// The worker-thread half of WriteResultFileAsync: opens the partial file and runs the backend call with a sink that
// writes each piece in order. A write error stops the backend (the sink returns non-zero) and is reported as an I/O
// error, not as a cancellation.
internal static unsafe class ResultFileBackend
{
    internal static int Write(nint project, string partialPath, ProjectBackend.Bridge bridge,
                              Func<nint, nint, nint, int> call, CancellationToken cancel)
    {
        FileStream stream;
        try
        {
            stream = new FileStream(partialPath, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return Native.ErrIo;
        }
        using (stream)
        {
            var sink = new SinkWriter(stream, cancel);
            int rc = call(project, sink.Pointer, bridge.Pointer);
            sink.KeepAlive();
            bridge.KeepAlive();
            if (sink.WriteFailed)
                return Native.ErrIo;
            if (rc != 0)
                return rc;
            try
            {
                stream.Flush();
                return 0;
            }
            catch (IOException)
            {
                return Native.ErrIo;
            }
        }
    }

    // loomora_sink_fn over a FileStream: each piece goes to the file in order. A write error or a cancellation
    // returns 1, which stops the backend; a write error is kept for the caller.
    private sealed unsafe class SinkWriter
    {
        private readonly FileStream stream;
        private readonly CancellationToken cancel;
        private readonly SinkCallback callback;

        internal SinkWriter(FileStream stream, CancellationToken cancel)
        {
            this.stream = stream;
            this.cancel = cancel;
            callback = Invoke;
            Pointer = Marshal.GetFunctionPointerForDelegate(callback);
        }

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        private delegate int SinkCallback(nint user, nint data, nuint length);

        internal nint Pointer { get; }

        internal bool WriteFailed { get; private set; }

        internal void KeepAlive() => GC.KeepAlive(callback);

        private int Invoke(nint user, nint data, nuint length)
        {
            if (cancel.IsCancellationRequested)
                return 1;
            try
            {
                stream.Write(new ReadOnlySpan<byte>((byte*)data, checked((int)length)));
                return 0;
            }
            catch (Exception)
            {
                WriteFailed = true; // never let an exception cross into C
                return 1;
            }
        }
    }
}

// A result of the open project as the path export page lists it: its identifier, its name, and whether it depends
// on a 3D frame (not offered by the path export, FR-013).
internal sealed record ResultChoice(uint Id, string Name, bool Is3D);

internal static class ResultChoices
{
    // The results of the open project in display order, read from the saved file that an export reads. A result
    // depends on the frame it names: it is 3D when that frame is a 3D frame.
    internal static IReadOnlyList<ResultChoice> Of(ProjectSession session)
    {
        var choices = new List<ResultChoice>();
        if (!session.HasProject || session.ReaderHandle == 0)
            return choices;
        nint reader = session.ReaderHandle;
        foreach (uint id in session.Items(Native.KindResult))
        {
            byte[]? json = LayoutBackend.ReaderItem(reader, Native.KindResult, id);
            (string name, uint frame) = json == null ? (string.Empty, 0u) : ReadResult(json);
            string label = name.Length == 0 ? "Result " + id.ToString(CultureInfo.InvariantCulture) : name;
            choices.Add(new ResultChoice(id, label, IsFrame3D(reader, frame)));
        }
        return choices;
    }

    private static (string Name, uint Frame) ReadResult(byte[] json)
    {
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            JsonElement root = document.RootElement;
            string name = root.TryGetProperty("name", out JsonElement n) && n.ValueKind == JsonValueKind.String
                ? n.GetString() ?? string.Empty
                : string.Empty;
            uint frame = root.TryGetProperty("frame", out JsonElement f) && f.TryGetUInt32(out uint value) ? value : 0u;
            return (name, frame);
        }
        catch (JsonException)
        {
            return (string.Empty, 0u);
        }
    }

    private static bool IsFrame3D(nint reader, uint frame)
    {
        byte[]? json = LayoutBackend.ReaderItem(reader, Native.KindFrame, frame);
        if (json == null)
            return false;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            return document.RootElement.TryGetProperty("kind", out JsonElement kind) &&
                   kind.ValueKind == JsonValueKind.String && kind.GetString() == "3d";
        }
        catch (JsonException)
        {
            return false;
        }
    }
}
