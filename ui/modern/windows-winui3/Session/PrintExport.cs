// The nail template and the nail files of the Nail positioning page (spec 004, T081). The nails are read from the
// saved file (the reader) of the layout chosen on the page, or else of the layout of a result on a 2D support: a file made from a project with unsaved changes
// would leave the changes out, so the same rule as the project export applies (Session/ProjectCommands.cs).
// The backend makes the bytes (loomora_export_nail_template, loomora_nails_export). This file calls it on a worker
// thread, with progress and Cancel through the session operation (ProjectSession.BeginOperation), and writes the
// bytes to a partial file that replaces the destination only when everything worked.
// Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md, research.md D7, core/include/loomora_export.h,
// core/include/loomora_nails.h.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

// The format of a nail file (LOOMORA_NAILS_EXPORT_* of loomora_nails.h). TSV is not offered on the page.
internal enum NailFileFormat
{
    Csv = 1,
    Json = 3,
    Svg = 4,
    Dxf = 5,
    GCode = 6,
}

// The choices of the template on the page: A3 paper (false: A4), the overlap of two tiles and the print margin, in
// millimetres (the backend refuses a NaN or an out-of-range value). The scale is 100 %: the page has no scale control.
internal sealed record TemplateSettings(bool A3Paper, double OverlapMm, double MarginMm);

// The nails a template or a nail file is made from: the nails of a result on a 2D support (Result), or those of the fixed
// nail set chosen on the page (Result is null then). Layout is the fixed nail set whose frame gives the bounding box in
// millimetres (the template is centred on it).
internal sealed record NailSource(uint? Result, uint Layout, double WidthMm, double HeightMm);

// The nail plan of a nailing area: its nails in millimetres, one label entry per nail (null for a nail without one), the shape JSON
// of the nailing area and its name.
internal sealed record NailingAreaPlan(IReadOnlyList<Prototype.LayoutNailMm> Nails, IReadOnlyList<string?> Labels,
                                string ShapeJson, string NailingAreaName);

// The reads of the Nail positioning page and the reason why its exports are not offered.
internal static class NailExports
{
    // The first result of the project, in display order, whose layout is on a 2D support: the results on a 3D
    // support are listed read-only and are never exported (research D17). Null when there is none, or no saved file.
    public static NailSource? FirstTwoDimensional(ProjectSession session)
    {
        nint reader = session.ReaderHandle;
        if (!session.HasProject || reader == 0)
            return null;
        var store = new LayoutStore(session);
        IReadOnlyList<FrameInfo> frames = store.Frames();
        IReadOnlyList<LayoutInfo> layouts = store.Layouts(frames);
        foreach (uint result in session.Items(Native.KindResult))
        {
            uint? layoutId = LayoutOfResult(reader, result);
            if (layoutId == null)
                continue;
            LayoutInfo? layout = layouts.FirstOrDefault(candidate => candidate.Id == layoutId.Value);
            if (layout == null || layout.Is3D)
                continue;
            FrameInfo? frame = frames.Find(layout.Frame);
            if (frame == null)
                continue;
            return new NailSource(result, layout.Id, frame.WidthMm, frame.HeightMm);
        }
        return null;
    }

    // The layout the page chose (its list of 2D layouts), with the bounding box of its frame, as FirstTwoDimensional gives
    // it for a result. Null when the layout is not in the project, is on a 3D support (never exported, research D17), or
    // there is no saved file.
    public static NailSource? ForLayout(ProjectSession session, uint layoutId)
    {
        nint reader = session.ReaderHandle;
        if (!session.HasProject || reader == 0)
            return null;
        var store = new LayoutStore(session);
        IReadOnlyList<FrameInfo> frames = store.Frames();
        LayoutInfo? layout = store.Layouts(frames).FirstOrDefault(candidate => candidate.Id == layoutId);
        if (layout == null || layout.Is3D)
            return null;
        FrameInfo? frame = frames.Find(layout.Frame);
        return frame == null ? null : new NailSource(null, layout.Id, frame.WidthMm, frame.HeightMm);
    }

    // Why the nail template and the nail files cannot be exported now; null when they can.
    public static string? Reason(ProjectSession session, NailSource? source)
    {
        if (!session.HasProject)
            return "There is no project to export from. Create or open a project with the buttons of the title bar.";
        if (session.IsBusy)
            return "Another operation is in progress.";
        if (session.Path == null)
            return "This project has not been saved yet, and the nail files are made from the saved file. " +
                   "Use Save as in the title bar first.";
        if (session.IsDirty)
            return "The project has unsaved changes, and the nail files are made from the saved file. " +
                   "Save the project first.";
        if (source == null)
            return session.Items(Native.KindResult).Count == 0
                ? "The project has no result to place the nails of."
                : "The results of this project are on 3D supports. " + (Unavailable.Find("support.3d")?.Reason ?? string.Empty);
        return null;
    }

    // The next step after a failed export, by cause.
    public static string NextStep(int code)
    {
        switch (code)
        {
            case Native.ErrIo:
                return "Check that the folder exists, is not read-only and has enough free space, then try again, " +
                       "or choose another file.";
            case Native.ErrInvalid:
            case Native.ErrInvalidItem:
                return "Check the options, then try again.";
            case Native.ErrNoMemory:
            case Native.ErrTooLargeForPlatform:
                return "Close other applications, then try again.";
            default:
                return "Try again.";
        }
    }

    // The reason of a failed export, by code of the backend.
    internal static string ReasonOf(int code)
    {
        switch (code)
        {
            case Native.ErrNotFound:
                return "The layout of the result was not found in the saved file.";
            case Native.ErrInvalidItem:
                return "The layout has no nail, or one of its nails cannot be exported.";
            case Native.ErrInvalid:
                return "The export options are not valid: check the margin, the overlap, the feed rate and the paper size.";
            default:
                return ProjectSession.CodeText(code);
        }
    }

    private static uint? LayoutOfResult(nint reader, uint result)
    {
        byte[]? bytes = LayoutBackend.ReaderItem(reader, Native.KindResult, result);
        if (bytes == null)
            return null;
        try
        {
            using JsonDocument document = JsonDocument.Parse(bytes);
            if (document.RootElement.TryGetProperty("layout", out JsonElement layout) &&
                layout.TryGetUInt32(out uint id))
                return id;
        }
        catch (JsonException)
        {
            // an unreadable result has no layout here
        }
        return null;
    }
}

// The exports of the Nail positioning page, as operations of the session: refused like the project export when the
// project cannot be exported now, run on a worker thread, cancelled through the session operation (Cancel of the progress
// dialog), and a failed or cancelled one leaves no file behind.
internal sealed partial class ProjectSession
{
    private const string NailNotWritten =
        "No file was written: the project is unchanged and a file already at that place was left intact.";

    // The PDF template of the layout of `source` (loomora_export_nail_template), written to `path`. `progress` is called
    // after each page; the operation can be cancelled (CancelOperation or `cancel`).
    public async Task<SessionResult> ExportTemplateAsync(string path, NailSource source, TemplateSettings settings,
                                                         Action<ulong, ulong>? progress = null,
                                                         CancellationToken cancel = default)
    {
        SessionResult? refused = RefuseNailExport(path, source);
        if (refused != null)
            return refused;
        nint readerHandle = reader;
        busy = true;
        RaiseChanged();
        using CancellationTokenSource linked = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Exporting", path, linked);
        try
        {
            ProjectBackend.Bridge bridge = MakeBridge(TrackProgress(progress), linked.Token);
            int code = await RunWorker(
                () => NailBackend.WriteTemplate(readerHandle, source, settings, path, bridge, linked.Token),
                failed => failed);
            return code == 0 ? SessionResult.Ok() : SessionResult.Fail(code, NailExports.ReasonOf(code), NailNotWritten);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // One nail file of the layout of `source` in `format` (loomora_nails_export), written to `path`. The feed rate is
    // the G-code feed in millimetres per minute; the other formats ignore it.
    public async Task<SessionResult> ExportNailFileAsync(string path, NailSource source, NailFileFormat format,
                                                         double feedMmMin, CancellationToken cancel = default)
    {
        SessionResult? refused = RefuseNailExport(path, source);
        if (refused != null)
            return refused;
        nint readerHandle = reader;
        busy = true;
        RaiseChanged();
        using CancellationTokenSource linked = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Exporting", path, linked);
        try
        {
            int code = await RunWorker(
                () => NailBackend.WriteNailFile(readerHandle, source, format, feedMmMin, path, linked.Token),
                failed => failed);
            return code == 0 ? SessionResult.Ok() : SessionResult.Fail(code, NailExports.ReasonOf(code), NailNotWritten);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // The nail plan of a layout, written to `path` at actual size: the nails of the layout, their labels (one entry per nail,
    // null for none), the outline of its nailing area and its name (`plan`). The paper, the margin and the overlap come from `settings`.
    // Refused like the other nail exports of `source`, and cancelled through `cancel` like them.
    public async Task<SessionResult> ExportNailingAreaPlanAsync(string path, NailSource source, NailingAreaPlan plan, TemplateSettings settings,
                                                         CancellationToken cancel = default)
    {
        SessionResult? refused = RefuseNailExport(path, source);
        if (refused != null)
            return refused;
        if (plan.Labels.Count != plan.Nails.Count)
            throw new ArgumentException("There must be one label entry per nail.", nameof(plan));
        busy = true;
        RaiseChanged();
        using CancellationTokenSource linked = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Exporting", path, linked);
        try
        {
            ProjectBackend.Bridge bridge = MakeBridge(TrackProgress(null), linked.Token);
            int code = await RunWorker(
                () => NailBackend.WriteNailingAreaPlan(plan, settings, path, bridge, linked.Token),
                failed => failed);
            return code == 0 ? SessionResult.Ok() : SessionResult.Fail(code, NailExports.ReasonOf(code), NailNotWritten);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // The outline of the nailing area of a stored layout, as the shape module writes it (SupportStore.ShapeJson), read from the saved
    // parameters. Null when the layout keeps no nailing area or its nailing area cannot be read.
    public async Task<string?> NailingAreaShapeJsonAsync(uint layout)
    {
        string? nailingAreaJson = (await new LayoutStore(this).ParamsOfAsync(layout)).NailingAreaJson;
        if (nailingAreaJson == null)
            return null;
        Prototype.ShapeSpec? spec = Prototype.SupportStore.ShapeFromParamsJson(nailingAreaJson, out double[]? polyline);
        return spec == null ? null : Prototype.SupportStore.ShapeJson(spec, polyline);
    }

    // The labels of stored nails, in the order of `nailIds`: null for a nail without one. Read under the reader lock, as the
    // other reads of the session do. Without a reader, every label is null.
    public IReadOnlyList<string?> StoredNailLabels(uint layout, IReadOnlyList<uint> nailIds)
    {
        var labels = new List<string?>(nailIds.Count);
        lock (BlockSources.ReaderLock)
        {
            nint handle = reader;
            foreach (uint nailId in nailIds)
            {
                string label = handle == 0 ? string.Empty : BlockSources.ReadLabel(handle, layout, nailId);
                labels.Add(label.Length == 0 ? null : label);
            }
        }
        return labels;
    }

    // The refusal every nail export shares: no destination, or another operation running. Null when it may start.
    private SessionResult? RefuseNailStart(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
            return Refused("No destination file was given.", NailNotWritten);
        return RefuseWhenBusy(NailNotWritten);
    }

    private SessionResult? RefuseNailExport(string path, NailSource source)
    {
        SessionResult? start = RefuseNailStart(path);
        if (start != null)
            return start;
        string? reason = NailExports.Reason(this, source);
        return reason == null ? null : Refused(reason, NailNotWritten);
    }
}

// The calls into Native.cs of the Nail positioning exports: unsafe code kept out of the async methods above. Each
// method runs on a worker thread and returns the backend code (0 when the file was written).
internal static unsafe class NailBackend
{
    private const int ReadBlock = 4096;
    private const int PageA4 = 1; // LOOMORA_PAGE_A4
    private const int PageA3 = 2; // LOOMORA_PAGE_A3
    private const double FullScalePercent = 100;

    // The PDF template of the layout's nails (loomora_export_nail_template) with their labels and no shape: each nail
    // shows its label, or its identifier when it has none.
    internal static int WriteTemplate(nint reader, NailSource source, TemplateSettings settings, string path,
                                      ProjectBackend.Bridge bridge, CancellationToken cancel)
    {
        using NailSet? set = ReadNails(reader, source);
        if (set == null)
            return Native.ErrNotFound;
        nint[]? labels = ReadLabels(set);
        if (labels == null)
            return Native.ErrInternal;
        try
        {
            fixed (nint* labelPointers = labels)
            {
                var input = new Native.LoomoraNailTemplateInput
                {
                    Nails = set.Pointer,
                    Labels = (byte**)labelPointers,
                    NailCount = (nuint)set.Count,
                    ShapeJson = null,
                    NailingAreaName = null,
                };
                Native.LoomoraPdfTemplateOptions options = TemplateOptions(source.WidthMm, source.HeightMm, settings);
                return WriteSheets(path, bridge, cancel, options, input);
            }
        }
        finally
        {
            FreeLabels(labels);
        }
    }

    // The options of a template: the frame box (not read with a shape), 100 % scale, the paper, the overlap and the margin.
    private static Native.LoomoraPdfTemplateOptions TemplateOptions(double widthMm, double heightMm,
                                                                    TemplateSettings settings) =>
        new Native.LoomoraPdfTemplateOptions
        {
            WidthMm = widthMm,
            HeightMm = heightMm,
            ScalePercent = FullScalePercent,
            Page = settings.A3Paper ? PageA3 : PageA4,
            OverlapMm = settings.OverlapMm,
            MarginMm = settings.MarginMm,
        };

    // Streams the sheets of loomora_export_nail_template into a partial file that replaces `path` only when every sheet
    // was written. The caller keeps the arrays and strings of `input` alive for the call.
    private static int WriteSheets(string path, ProjectBackend.Bridge bridge, CancellationToken cancel,
                                   Native.LoomoraPdfTemplateOptions options, Native.LoomoraNailTemplateInput input)
    {
        string partial = PartialPath(path);
        bool writeFailed = false;
        int code = Native.ErrInternal;
        try
        {
            using (var file = new FileStream(partial, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                Native.SinkCallback sink = (user, data, length) =>
                {
                    if (cancel.IsCancellationRequested)
                        return 1;
                    try
                    {
                        file.Write(new ReadOnlySpan<byte>(data, checked((int)length)));
                        return 0;
                    }
                    catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
                    {
                        writeFailed = true;
                        return 1;
                    }
                };
                nint sinkPointer = Marshal.GetFunctionPointerForDelegate(sink);
                code = Native.ExportNailTemplate(&options, &input, sinkPointer, 0, bridge.Pointer);
                bridge.KeepAlive();
                GC.KeepAlive(sink);
            }
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return Publish(partial, path, Native.ErrIo);
        }
        return Publish(partial, path, writeFailed && code == Native.ErrCancelled ? Native.ErrIo : code);
    }

    // The nail plan of a nailing area (loomora_export_nail_template with the outline of the nailing area), streamed into a partial file that
    // replaces `path` only when the whole plan was written.
    internal static int WriteNailingAreaPlan(NailingAreaPlan plan, TemplateSettings settings, string path, ProjectBackend.Bridge bridge,
                                      CancellationToken cancel)
    {
        var nails = new Native.LoomoraNail[plan.Nails.Count];
        for (int i = 0; i < nails.Length; i++)
        {
            Prototype.LayoutNailMm nail = plan.Nails[i];
            nails[i] = new Native.LoomoraNail
            {
                Id = checked((uint)nail.Id),
                X = nail.X,
                Y = nail.Y,
                Diameter = nail.DiameterMm,
            };
        }
        nint[] labels = plan.Labels.Select(LabelPointer).ToArray();
        nint shape = Marshal.StringToCoTaskMemUTF8(plan.ShapeJson);
        nint nailingArea = Marshal.StringToCoTaskMemUTF8(plan.NailingAreaName);
        try
        {
            fixed (Native.LoomoraNail* nailPointer = nails)
            fixed (nint* labelPointers = labels)
            {
                var input = new Native.LoomoraNailTemplateInput
                {
                    Nails = nailPointer,
                    Labels = (byte**)labelPointers,
                    NailCount = (nuint)nails.Length,
                    ShapeJson = (byte*)shape,
                    NailingAreaName = (byte*)nailingArea,
                };
                // The outline gives the box, so the width and the height are not read.
                Native.LoomoraPdfTemplateOptions options = TemplateOptions(0, 0, settings);
                return WriteSheets(path, bridge, cancel, options, input);
            }
        }
        finally
        {
            FreeLabels(labels);
            Marshal.FreeCoTaskMem(shape);
            Marshal.FreeCoTaskMem(nailingArea);
        }
    }

    // One nail file (loomora_nails_export) of the layout's nails, in memory, then written to a partial file.
    internal static int WriteNailFile(nint reader, NailSource source, NailFileFormat format, double feedMmMin,
                                      string path, CancellationToken cancel)
    {
        using NailSet? set = ReadNails(reader, source);
        if (set == null)
            return Native.ErrNotFound;
        if (set.Count == 0)
            return Native.ErrInvalidItem;
        if (cancel.IsCancellationRequested)
            return Native.ErrCancelled;
        nint[]? labels = ReadLabels(set);
        if (labels == null)
            return Native.ErrInternal;
        try
        {
            int code = FormatNails(set, labels, format, feedMmMin, out byte[]? text);
            return code != 0 || text == null ? code : WriteBytes(path, text);
        }
        finally
        {
            FreeLabels(labels);
        }
    }

    // The nails as the backend writes them: the text length first, then the text in a buffer of that length.
    private static int FormatNails(NailSet set, nint[] labels, NailFileFormat format, double feedMmMin,
                                   out byte[]? text)
    {
        text = null;
        fixed (nint* pointers = labels)
        {
            long needed = Native.NailsExport((int)format, set.Pointer, (byte**)pointers, (nuint)set.Count,
                                             feedMmMin, null, 0);
            if (needed < 0)
                return (int)needed;
            if (needed == 0)
                return Native.ErrInternal;
            var buffer = new byte[needed];
            fixed (byte* output = buffer)
            {
                long written = Native.NailsExport((int)format, set.Pointer, (byte**)pointers, (nuint)set.Count,
                                                  feedMmMin, output, (nuint)buffer.Length);
                if (written != needed)
                    return Native.ErrInternal;
            }
            text = buffer;
            return 0;
        }
    }

    // One label pointer per nail, in the order of the set: NULL for a nail without a label.
    private static nint[]? ReadLabels(NailSet set)
    {
        var labels = new nint[set.Count];
        for (int first = 0; first < set.Count; first += ReadBlock)
        {
            NailRow[]? rows = set.ReadRows(first, Math.Min(ReadBlock, set.Count - first));
            if (rows == null)
            {
                FreeLabels(labels);
                return null;
            }
            foreach (NailRow row in rows)
                labels[row.Index] = LabelPointer(row.Label);
        }
        return labels;
    }

    // A NUL-terminated UTF-8 copy of the label, freed by FreeLabels. NULL for no label.
    private static nint LabelPointer(string? label) =>
        string.IsNullOrEmpty(label) ? 0 : Marshal.StringToCoTaskMemUTF8(label);

    private static void FreeLabels(nint[] labels)
    {
        foreach (nint label in labels)
            if (label != 0)
                Marshal.FreeCoTaskMem(label);
    }

    // The nails of a source as a private set, read from the saved file under the reader lock (null when not found): the
    // nails of a result (its stored nails, or its layout nails), else the nails of the chosen fixed nail set.
    private static NailSet? ReadNails(nint reader, NailSource source)
    {
        lock (BlockSources.ReaderLock)
        {
            if (source.Result is not uint result)
                return NailSet.FromReader(reader, source.Layout);
            long total = Native.ResultNailCount(reader, result);
            if (total < 0)
                return null;
            var nails = new Native.LoomoraNail[total];
            fixed (Native.LoomoraNail* pointer = nails)
            {
                if (Native.ResultReadNails(reader, result, 0, (nuint)nails.Length, pointer) != total)
                    return null;
            }
            return NailSet.FromNails(nails);
        }
    }

    private static string PartialPath(string path) => path + "." + Guid.NewGuid().ToString("N") + ".part";

    private static int WriteBytes(string path, byte[] bytes)
    {
        string partial = PartialPath(path);
        try
        {
            File.WriteAllBytes(partial, bytes);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            DeleteIfExists(partial);
            return Native.ErrIo;
        }
        return Publish(partial, path, 0);
    }

    // Moves a finished partial file to its destination, replacing an older file only now. The partial file never
    // outlives this call.
    private static int Publish(string partial, string path, int code)
    {
        try
        {
            if (code == 0)
                File.Move(partial, path, overwrite: true);
            return code;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return Native.ErrIo;
        }
        finally
        {
            DeleteIfExists(partial);
        }
    }

    private static void DeleteIfExists(string path)
    {
        try
        {
            if (File.Exists(path))
                File.Delete(path);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // Left behind: it has a unique name and is never read again.
        }
    }
}
