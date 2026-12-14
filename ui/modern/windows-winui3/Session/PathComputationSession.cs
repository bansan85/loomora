// The path computation of the Compute path page (spec 006, T057): one job of the backend (loomora_path_job) and its
// lifecycle. The session calls the C API and nothing else: it passes the request and the target picture, runs the job
// on a worker thread (loomora_path_job_advance, 50 lines per call), publishes the progress on the UI thread as observable
// properties, and saves the result: the steps, the settings, the thumbnail and the result object are built by the backend,
// and the editor stores them (loomora_editor_add_result). The progress callback runs after each line (CPU) or each batch
// (GPU) and reads only the stop flag. No stop condition, no length rounding and no JSON is computed here (constitution II,
// CONST-2). The job is used by one thread at a time: every call on it takes _gate.
// Source: docs/implementation/specs/006-path-computation/contracts/ui-compute-path.md ("Session flows"), contracts/c-api-path.md,
// tasks.md T057. The GPU functions of spec 009 are called only when the API version is 2 (HasGpuFunctions).
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// The bytes of a result as the editor stores them, built by the worker side of Save (before the editor call).
internal sealed record PathResultParts(string Json, Native.LoomoraStep[] Steps, byte[] Thumbnail, string Settings);

internal sealed class PathComputationSession : INotifyPropertyChanged, IDisposable
{
    // loomora_path_progress.phase.
    internal const uint PhasePrepare = 0;
    internal const uint PhaseRun = 1;
    internal const uint PhaseFinished = 2;
    internal const uint PhaseStopped = 3;

    // loomora_path_api_version(): 1 has the CPU functions, 2 adds the GPU functions (contracts/c-api-path-gpu.md).
    internal const uint ApiVersionCpu = 1;
    internal const uint ApiVersionGpu = 2;

    // True when the library has the GPU functions. Call them only under this test: a version 1 library has no entry point for them.
    internal static bool HasGpuFunctions => Native.PathApiVersion() == ApiVersionGpu;

    // A call of the API that writes into a caller buffer and returns its length (or a negative code).
    internal unsafe delegate long ByteCall(byte* buffer, nuint capacity);

    // The lines of one loomora_path_job_advance call: the page is refreshed between two calls.
    private const uint LinesPerCall = 50;

    // The text of a refusal for memory (LOOMORA_ERR_NO_MEMORY), the same at create and at validate.
    internal const string NoMemoryText = "Not enough memory for this computation";

    // The start of a refusal of the engine (contracts/c-api-path-gpu.md, "Refusals"): shown under the engine control.
    private const string EngineRefusalStart = "engine: ";

    internal static bool IsEngineRefusal(string text) => text.StartsWith(EngineRefusalStart, StringComparison.Ordinal);

    // The one session of the application: the job of the Compute path page, at most one at a time (FR-019).
    public static PathComputationSession Shared { get; } = new PathComputationSession();

    // The memory the job may use for its canvas: the physical memory the system reports available (Services/Memory.cs, T074).
    public static ulong AvailableBytes => Memory.AvailablePhysicalBytes();

    // The memory a request is checked and created with. The test double gives a GPU request the memory of
    // LOOMORA_TEST_GPU_MEMORY_BYTES, so that the GPU size check does not depend on the host. The CPU keeps AvailableBytes.
    private static ulong AvailableFor(string requestJson)
    {
#if LOOMORA_UI_TEST_DOUBLE
        string? forced = Environment.GetEnvironmentVariable("LOOMORA_TEST_GPU_MEMORY_BYTES");
        if (forced != null && JsonNode.Parse(requestJson)?["engine"]?.GetValue<string>() == "gpu")
            return ulong.Parse(forced, NumberStyles.None, CultureInfo.InvariantCulture);
#endif
        return AvailableBytes;
    }

    // Guards the job handle: the worker holds it during an advance call, the preview and the save take it too.
    private readonly object _gate = new object();
    private readonly Native.ProgressCallback _callback;
    private readonly nint _callbackPointer;

    // The UI thread the progress is marshalled to (captured when the run starts).
    private SynchronizationContext? _ui;
    private nint _job;
    private volatile bool _stopRequested;
    private bool _running;
    private bool _freeWhenDone;

    // Completes when the run ends (after Finish); the items the run uses (FR-015).
    private TaskCompletionSource<bool>? _ended;
    private uint? _frame;
    private uint? _layout;
    private uint? _image;
    private uint? _composition;
    private uint[] _spools = Array.Empty<uint>();

    public PathComputationSession()
    {
        _callback = OnProgress;
        _callbackPointer = Marshal.GetFunctionPointerForDelegate(_callback);
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    // The progress of the job, as loomora_path_progress gives it. Changes are raised on the UI thread.
    public uint Phase { get; private set; } = PhasePrepare;
    public uint StopReason { get; private set; }
    public ulong Lines { get; private set; }
    public double LengthMm { get; private set; }
    public double ErrorPercent { get; private set; }
    public uint Level { get; private set; }
    public uint CanvasWidth { get; private set; }
    public uint CanvasHeight { get; private set; }

    // The refusal or failure of the last run, for the page to show; null when there is none.
    public string? Error { get; private set; }

    // The engine report of the job as JSON text (loomora_path_job_engine), null without a job or without the GPU functions.
    // Set on the UI thread when the job is created and when its run ends: never while the worker advances the job.
    public string? EngineJson { get; private set; }

    public bool HasJob => _job != 0;
    public bool IsRunning => _running;

    // A job that has stopped (finished or stopped by the person) and can be saved or discarded.
    public bool IsDone => HasJob && !_running && (Phase == PhaseFinished || Phase == PhaseStopped);

    // The request of a run or of its validation for a composition (spec 007, T055, FR-028): the compute_path object with the
    // composition id only. The backend reads the support, the nail layout, the picture, the offset and the adjustments from the
    // composition (contracts/c-api.md, path request), so frame, layout and image are not sent. Null when the object is unreadable.
    public static string? CompositionRequest(string? requestJson, CompositionParams composition)
    {
        if (requestJson == null || composition.Id is not uint id || JsonNode.Parse(requestJson) is not JsonObject request)
            return null;
        request.Remove("frame");
        request.Remove("layout");
        request.Remove("image");
        request["composition"] = id;
        return request.ToJsonString();
    }

    // The first refusal of loomora_path_validate for the request, the text the backend wrote ("field: rule", shown as it
    // is, spec 006 D-UI2), or null when the request is valid. Only the project is read, as it stands (unsaved changes
    // included): nothing is saved or started. The refusal also gives the reason when the project cannot be read.
    internal static async Task<string?> ValidateAsync(ProjectSession session, string requestJson)
    {
        (ProjectSession.ReaderLease? lease, string? refusal) = await session.LeaseReaderAsync();
        if (lease == null)
            return refusal;
        using (lease)
            return ValidateWith(lease.Handle, requestJson);
    }

    private static unsafe string? ValidateWith(nint reader, string requestJson)
    {
        byte[] message = new byte[1024];
        int rc;
        fixed (byte* buffer = message)
            rc = Native.PathValidate(reader, requestJson, AvailableFor(requestJson), buffer, (nuint)message.Length);
        if (rc == 0)
            return null;
        int length = Array.IndexOf(message, (byte)0);
        string text = Encoding.UTF8.GetString(message, 0, length < 0 ? message.Length : length);
        // A GPU refusal of the size or the memory is LOOMORA_ERR_NO_MEMORY with its engine text: the text is kept.
        if (IsEngineRefusal(text))
            return text;
        if (rc == Native.ErrNoMemory)
            return NoMemoryText;
        return text.Length > 0 ? text : ProjectSession.CodeText(rc);
    }

    // Starts a job on the target of the composition (FR-028: its picture, with its geometry), with the request JSON of
    // CompositionRequest. Returns null when the run started, else the reason it did not.
    public async Task<string?> StartAsync(ProjectSession session, string requestJson, CompositionParams composition)
    {
        if (_running)
            return "A computation is already running.";
        if (HasJob)
            return "Save or discard the computation first.";
        uint apiVersion = Native.PathApiVersion();
        if ((apiVersion != ApiVersionCpu && apiVersion != ApiVersionGpu) || Native.PathProgressSize != 48
            || Native.PathSegmentSize != 32)
            return "The path computation library does not match this interface.";

        RgbaImage picture;
        try
        {
            picture = await LoadTargetAsync(session, composition);
        }
        catch (PictureException error)
        {
            return error.Message;
        }
        // The job is created from the project as it stands (unsaved changes included); the reader is given back once it is made.
        (ProjectSession.ReaderLease? lease, string? leaseRefusal) = await session.LeaseReaderAsync();
        if (lease == null)
            return leaseRefusal;
        ulong available = AvailableFor(requestJson);
        nint reader = lease.Handle;
        int rc;
        nint job;
        string? engineRefusal = null;
        try
        {
            (rc, job) = await Task.Run(() => CreateJob(reader, requestJson, picture, available));
            if (rc != 0)
                engineRefusal = await EngineRefusalAsync(reader, requestJson);
        }
        finally
        {
            lease.Dispose();
        }
        if (rc != 0)
            return engineRefusal ?? (rc == Native.ErrNoMemory ? NoMemoryText : ProjectSession.CodeText(rc));

        _ui = SynchronizationContext.Current;
        _job = job;
        EngineJson = ReadEngineJson();
        _stopRequested = false;
        _freeWhenDone = false;
        _ended = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        ReadUses(requestJson, composition);
        _running = true;
        Error = null;
        Phase = PhasePrepare;
        StopReason = 0;
        Lines = 0;
        RaiseChanged();
        _ = Task.Run(() => RunLoop(job));
        return null;
    }

    // Saves the stopped or finished job as a result of the project: the steps, the settings and the thumbnail (built by the
    // backend), the result object (name and the UTC time from the clock), then the editor stores them. The job is
    // dropped after a successful save. Returns the editor's result; a refusal is not a change.
    public async Task<SessionResult> SaveAsync(ProjectSession session, string name)
    {
        if (!IsDone)
            return SessionResult.Fail(Native.ErrInvalid, "Run the computation first.", "The project is unchanged.");
        string createdAt = Clock.UtcTimestamp();
        (PathResultParts? parts, string? refusal) = await Task.Run(() => CollectResult(name, createdAt));
        if (parts == null)
            return SessionResult.Fail(Native.ErrInvalid, refusal ?? "Nothing to save.", "The project is unchanged.");

        SessionResult saved = await session.EditAsync(editor => AddResult(editor, parts));
        if (saved.Succeeded)
            Discard();
        return saved;
    }

    // The drawing of the job as RGBA8 on white, the longer side at most maxSide (loomora_path_job_preview). Null when
    // there is no job or it cannot be drawn. Runs on a worker thread; the caller refreshes the picture.
    public Task<RgbaImage?> PreviewAsync(uint maxSide) => Task.Run(() => ReadPreview(maxSide));

    // The drawing at the computation size as a PNG (loomora_path_job_canvas_png): the canvas of the job at its resolution level,
    // 0.5, 1 or 2 px per string. Null when there is no job or it cannot be drawn. Runs on a worker thread.
    public Task<byte[]?> CanvasPngAsync() => Task.Run(ReadCanvasPng);

    private unsafe byte[]? ReadCanvasPng()
    {
        lock (_gate)
        {
            if (_job == 0)
                return null;
            return ReadBytes((buffer, capacity) => Native.PathJobCanvasPng(_job, buffer, capacity));
        }
    }

    // The engine report of the job as JSON text, or null when there is no job or the library has no GPU functions. Called
    // only while no worker advances the job: StartAsync before the run starts, Finish after it ends.
    private unsafe string? ReadEngineJson()
    {
        lock (_gate)
        {
            if (_job == 0 || !HasGpuFunctions)
                return null;
            return ReadText((buffer, capacity) => Native.PathJobEngine(_job, buffer, capacity));
        }
    }

    // Stop (spec 006 T069, FR-007): the run ends after the line or the batch being drawn, within one second. The lines drawn
    // stay: the job is stopped and can be saved. Nothing happens when no run is in progress.
    public void Stop()
    {
        if (_running)
            _stopRequested = true;
    }

    // Stops the run, waits for its last line and drops the job: nothing from it is saved (FR-015). At once when no run is
    // in progress.
    public async Task StopAndDiscardAsync()
    {
        Task? ended = _running ? _ended?.Task : null;
        Stop();
        if (ended != null)
            await ended;
        Discard();
    }

    // True while a run is in progress and it uses the item (kind, id): its support, its nail layout, its image or one of
    // its spools. The removal of such an item asks first (FR-015).
    public bool Uses(int kind, uint id)
    {
        if (!_running)
            return false;
        switch (kind)
        {
            case Native.KindFrame:
                return _frame == id;
            case Native.KindLayout:
                return _layout == id;
            case Native.KindImage:
                return _image == id;
            case Native.KindSpool:
                return Array.IndexOf(_spools, id) >= 0;
            default:
                return false;
        }
    }

    // The items the run uses: the support, the nail layout and the picture of its composition (the request names only the
    // composition), and the spools of the request.
    private void ReadUses(string requestJson, CompositionParams composition)
    {
        var spools = new List<uint>();
        if (JsonNode.Parse(requestJson) is JsonObject request)
        {
            if (request["spools"] is JsonArray array)
                foreach (JsonNode? spool in array)
                    if (spool is JsonValue value && value.TryGetValue(out uint id))
                        spools.Add(id);
        }
        _composition = composition.Id;
        _frame = composition.Frame;
        _layout = composition.Layout;
        _image = composition.Image;
        _spools = spools.ToArray();
    }

    // The composition the job was started for, or null without a job.
    public uint? JobComposition => HasJob ? _composition : null;

    // The spool of the job, or null without a job. A computation holds exactly one spool (the request's spools array), so
    // every string of the job has its colour and its opacity (JobStage.SetPath).
    public uint? JobSpool => HasJob && _spools.Length > 0 ? _spools[0] : null;

    // The opacity of a spool (its "opacity" member), or null when the spool is unknown or has none.
    public static double? OpacityOf(SpoolRecord? spool) =>
        spool?.Raw["opacity"] is JsonValue value && value.TryGetValue(out double opacity) ? (double?)opacity : null;

    // From this opacity one layer blocks almost all the light, so a photograph may draw no string (ADR 0040).
    internal const double NoStringOpacity = 0.9;

    // The text of a finished run that drew no line. At a high opacity it names the opacity as the cause.
    internal static string NoStringText(double? opacity) =>
        opacity is { } value && value >= NoStringOpacity
            ? "No string can be drawn at opacity " + value.ToString("0.##", CultureInfo.InvariantCulture)
              + ": one layer blocks almost all the light. Lower the Opacity of the spool."
            : "No string can be drawn with these nails and parameters";

    // The nails the job visits, in the order of its steps: the lines drawn so far while a run goes on, all of them once it
    // stopped or finished. Null without a job. Read on a worker thread, under the lock of the job.
    public Task<uint[]?> StepNailsAsync() => Task.Run(ReadStepNails);

    private unsafe uint[]? ReadStepNails()
    {
        lock (_gate)
        {
            if (_job == 0)
                return null;
            long count = Native.PathJobStepCount(_job);
            if (count < 0)
                return null;
            if (count == 0)
                return Array.Empty<uint>();
            var steps = new Native.LoomoraStep[count];
            long read;
            fixed (Native.LoomoraStep* output = steps)
                read = Native.PathJobReadSteps(_job, 0, (nuint)count, output);
            if (read != count)
                return null;
            var nails = new uint[steps.Length];
            for (int i = 0; i < steps.Length; i++)
                nails[i] = steps[i].Nail;
            return nails;
        }
    }

    // The strings of the job in mm from the centre of the support, in the order of its steps: the segments the core computes, which
    // already hold the layout offset (the job works on the moved nails). Null without a job or when they cannot be read. Read on a
    // worker thread, under the lock of the job.
    public Task<(double Ax, double Ay, double Bx, double By)[]?> SegmentsAsync() => Task.Run(ReadSegments);

    // The size query (a null output) gives the count, then the segments are read. A read that gives another count is refused.
    private unsafe (double Ax, double Ay, double Bx, double By)[]? ReadSegments()
    {
        lock (_gate)
        {
            if (_job == 0)
                return null;
            long count = Native.PathJobSegments(_job, null, (nuint)0);
            if (count < 0)
                return null;
            if (count == 0)
                return Array.Empty<(double Ax, double Ay, double Bx, double By)>();
            var segments = new Native.LoomoraPathSegment[count];
            long read;
            fixed (Native.LoomoraPathSegment* output = segments)
                read = Native.PathJobSegments(_job, output, (nuint)count);
            if (read != count)
                return null;
            var strings = new (double Ax, double Ay, double Bx, double By)[segments.Length];
            for (int i = 0; i < segments.Length; i++)
                strings[i] = (segments[i].Ax, segments[i].Ay, segments[i].Bx, segments[i].By);
            return strings;
        }
    }

    // Drops the job: a stopped or finished job at once, a running one after its last line (the worker frees it).
    public void Discard()
    {
        if (_running)
        {
            _stopRequested = true;
            _freeWhenDone = true;
            return;
        }
        FreeNow();
    }

    public void Dispose() => Discard();

    // The worker: advances the job by LinesPerCall lines per call until it finishes, stops or fails. The progress is read
    // after each call and holds the counts of the whole job, so a call that adds many lines (a GPU batch) is one update.
    // Each call's progress is marshalled to the UI thread.
    private void RunLoop(nint job)
    {
        int rc = 0;
        try
        {
            while (true)
            {
                Native.LoomoraPathProgress progress;
                lock (_gate)
                {
                    rc = Native.PathJobAdvance(job, LinesPerCall, _callbackPointer, 0);
                    progress = ReadProgress(job);
                }
                Post(() => Apply(progress));
                if (rc != 0 || progress.Phase == PhaseFinished || progress.Phase == PhaseStopped)
                    break;
            }
        }
        catch (Exception)
        {
            rc = Native.ErrInternal;
        }
        int result = rc;
        Post(() => Finish(result));
    }

    // The progress callback of loomora_path_job_advance (after each line, or each batch on the GPU, on the worker thread):
    // non-zero stops the run. It takes no progress value: the progress comes from the job after each call (RunLoop).
    private int OnProgress(nint user, ulong done, ulong total) => _stopRequested ? 1 : 0;

    private void Finish(int rc)
    {
        _running = false;
        _ended?.TrySetResult(true);
        if (rc == Native.ErrNoMemory)
            Error = NoMemoryText;
        else if (rc != 0 && rc != Native.ErrCancelled)
            Error = ProjectSession.CodeText(rc);
        if (_freeWhenDone)
        {
            FreeNow();
            return;
        }
        EngineJson = ReadEngineJson();
        RaiseChanged();
    }

    private void Apply(Native.LoomoraPathProgress progress)
    {
        Phase = progress.Phase;
        StopReason = progress.StopReason;
        Lines = progress.Lines;
        LengthMm = progress.LengthMm;
        ErrorPercent = progress.ErrorPercent;
        Level = progress.Level;
        CanvasWidth = progress.CanvasW;
        CanvasHeight = progress.CanvasH;
        RaiseChanged();
    }

    private void FreeNow()
    {
        lock (_gate)
        {
            if (_job != 0)
            {
                Native.PathJobFree(_job);
                _job = 0;
            }
        }
        Phase = PhasePrepare;
        StopReason = 0;
        Lines = 0;
        LengthMm = 0;
        ErrorPercent = 0;
        Level = 0;
        CanvasWidth = 0;
        CanvasHeight = 0;
        Error = null;
        EngineJson = null;
        _freeWhenDone = false;
        RaiseChanged();
    }

    private void Post(Action action)
    {
        if (_ui != null)
            _ui.Post(_ => action(), null);
        else
            action();
    }

    private void RaiseChanged() => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(string.Empty));

    private unsafe (PathResultParts? Parts, string? Refusal) CollectResult(string name, string createdAt)
    {
        lock (_gate)
        {
            if (!IsDone)
                return (null, "Run the computation first.");
            long count = Native.PathJobStepCount(_job);
            if (count <= 0)
                return (null, "Nothing to save: no line was drawn.");

            var steps = new Native.LoomoraStep[count];
            long read;
            fixed (Native.LoomoraStep* output = steps)
                read = Native.PathJobReadSteps(_job, 0, (nuint)count, output);
            if (read != count)
                return (null, "The steps could not be read: " + ProjectSession.CodeText((int)read));

            string? settings = ReadText((buffer, capacity) => Native.PathJobSettings(_job, buffer, capacity));
            if (settings == null)
                return (null, "The settings could not be read.");

            long thumbnailSize = Native.PathJobThumbnailPng(_job, null, (nuint)0);
            if (thumbnailSize < 0)
                return (null, "The thumbnail could not be drawn: " + ProjectSession.CodeText((int)thumbnailSize));
            byte[]? thumbnail = ReadBytes((buffer, capacity) => Native.PathJobThumbnailPng(_job, buffer, capacity));
            if (thumbnail == null)
                return (null, "The thumbnail could not be read.");

            byte[] message = new byte[512];
            long needed;
            fixed (byte* text = message)
                needed = Native.PathJobResultJson(_job, name, createdAt, null, (nuint)0, text, (nuint)message.Length);
            if (needed < 0)
                return (null, Text(message).Length > 0 ? Text(message) : ProjectSession.CodeText((int)needed));
            string? json = ReadText((buffer, capacity) => Native.PathJobResultJson(_job, name, createdAt, buffer, capacity, null, (nuint)0));
            if (json == null)
                return (null, "The result could not be built.");

            return (new PathResultParts(json, steps, thumbnail, settings), null);
        }
    }

    private static unsafe int AddResult(nint editor, PathResultParts parts)
    {
        fixed (Native.LoomoraStep* steps = parts.Steps)
        fixed (byte* thumbnail = parts.Thumbnail)
        {
            return Native.EditorAddResult(editor, parts.Json, steps, (nuint)parts.Steps.Length, thumbnail,
                                          (nuint)parts.Thumbnail.Length, parts.Settings, out _);
        }
    }

    private unsafe RgbaImage? ReadPreview(uint maxSide)
    {
        lock (_gate)
        {
            if (_job == 0)
                return null;
            uint width;
            uint height;
            long needed = Native.PathJobPreview(_job, maxSide, null, 0, &width, &height);
            if (needed <= 0)
                return null;
            byte[] pixels = new byte[needed];
            long written;
            fixed (byte* buffer = pixels)
                written = Native.PathJobPreview(_job, maxSide, buffer, (nuint)pixels.Length, &width, &height);
            if (written != needed)
                return null;
            return new RgbaImage(pixels, (int)width, (int)height);
        }
    }

    // Creates the job on the target (copied by the backend). The request and the target are passed as they are.
    private static unsafe (int Rc, nint Job) CreateJob(nint reader, string requestJson, RgbaImage target, ulong available)
    {
        nint job;
        int rc;
        fixed (byte* pixels = target.Pixels)
            rc = Native.PathJobCreate(reader, requestJson, pixels, (uint)target.Width, (uint)target.Height, available,
                                      out job);
        return (rc, job);
    }

    // The message of a refused job creation when it is an engine refusal, else null. loomora_path_job_create gives no message,
    // so the validation of the same request gives it (contracts/c-api-path-gpu.md, "Refusals").
    private static async Task<string?> EngineRefusalAsync(nint reader, string requestJson)
    {
        string? message = await Task.Run(() => ValidateWith(reader, requestJson));
        return message != null && IsEngineRefusal(message) ? message : null;
    }

    // The target of a composition (FR-028): the picture of its image as the project saves it, with the mirror, the rotation and
    // the crop of the composition (ImageEditPipeline.BuildTargetAsync). Its adjustments are not baked in: the backend applies
    // those of the composition to the target (core/src/path/job.cpp), so they are applied once. Throws PictureException when
    // the picture cannot be read.
    private static async Task<RgbaImage> LoadTargetAsync(ProjectSession session, CompositionParams composition)
    {
        DecodedPicture source = await ImageEditPipeline.LoadSourceAsync(new ImageEditInput(null, session, composition.Image));
        var noAdjustments = new CompositionAdjustments(0, 0, 1, 0, null, false, false, "auto");
        return await ImageEditPipeline.BuildTargetAsync(source.Image, composition.Geometry, noAdjustments);
    }

    private static unsafe Native.LoomoraPathProgress ReadProgress(nint job)
    {
        Native.LoomoraPathProgress progress;
        Native.PathJobProgress(job, &progress);
        return progress;
    }

    // The two-call convention of the API: the length first (a null buffer), then the bytes. Null when the length is
    // negative or the second call does not give the same length.
    private static unsafe byte[]? ReadBytes(ByteCall call, int spare = 0)
    {
        long needed = call(null, (nuint)0);
        if (needed < 0)
            return null;
        byte[] bytes = new byte[needed + spare];
        long written;
        fixed (byte* pointer = bytes)
            written = call(pointer, (nuint)bytes.Length);
        return written == needed ? bytes : null;
    }

    // A text of the API: its UTF-8 bytes without the NUL terminator, or null. The API needs room for the terminator, so the
    // buffer has one byte more than the text.
    internal static string? ReadText(ByteCall call)
    {
        byte[]? bytes = ReadBytes(call, 1);
        return bytes == null ? null : Encoding.UTF8.GetString(bytes, 0, bytes.Length - 1);
    }

    // The first nail of a layout of the project as it stands, unsaved nails included (the default start nail, FR-004): read
    // through a reader leased from the session (ProjectSession.LeaseReaderAsync). Null when the project cannot be read, the
    // layout is not in it or it has no nail.
    public static async Task<uint?> FirstNailAsync(ProjectSession session, uint layout)
    {
        (ProjectSession.ReaderLease? lease, _) = await session.LeaseReaderAsync();
        if (lease == null)
            return null;
        using (lease)
            return ReadFirstNail(lease.Handle, layout);
    }

    private static unsafe uint? ReadFirstNail(nint reader, uint layout)
    {
        Native.LoomoraNail nail;
        long read = Native.LayoutReadNails(reader, layout, 0, (nuint)1, &nail);
        return read == 1 ? nail.Id : null;
    }

    // The text of a NUL-terminated UTF-8 buffer.
    private static string Text(byte[] buffer)
    {
        int end = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, end < 0 ? buffer.Length : end);
    }
}
