// The nail layouts of the open project for the nail layouts page: what it lists, the nails of one layout, the
// layout parameters kept in compute.json, and every change (add, save, remove, import). The page holds no
// rule of the project (principle II): the data comes from the session (the editor when there is one, else the
// reader), the changes go through the editor, and a change that removes results asks first through
// ProjectSession.EditWithDependentsAsync (the dependents dialog), which the backend decides.
// Source: docs/implementation/specs/004-winui3-functional-ui/tasks.md T063 and T064, data-model.md, ADR 0025 (the layouts keys of
// compute.json), core/include/loomora_nails.h.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

// A support of the project, with what a preview and an import need: its size, its outline (x, y pairs in mm from
// the centre, y up), its colour and its JSON, which the import checks the nails against.
internal sealed class FrameInfo
{
    internal FrameInfo(uint id, string name, bool is3D, double widthMm, double heightMm, double[] outline, string background,
                       string json)
    {
        Id = id;
        Name = name;
        Is3D = is3D;
        WidthMm = widthMm;
        HeightMm = heightMm;
        Outline = outline;
        Background = background;
        Json = json;
    }

    public uint Id { get; }
    public string Name { get; }
    public bool Is3D { get; }
    public double WidthMm { get; }
    public double HeightMm { get; }
    public double[] Outline { get; }

    // The colour of the support ("#rrggbb"), read with the frame: SupportStore.DefaultBackground when it has none or is invalid.
    public string Background { get; }
    public string Json { get; }

    // The outline of the support in a 32 px square, for a list or a combo box (not filled).
    public Microsoft.UI.Xaml.Media.Geometry? Thumbnail => Prototype.LayoutDrawing.Outline(this, 32);

    public override string ToString() => Name;
}

// A nail layout of the project. Is3D is true when its support is a 3D frame (listed read-only, "3D, planned").
internal sealed class LayoutInfo : System.ComponentModel.INotifyPropertyChanged
{
    internal LayoutInfo(uint id, string name, uint frame, bool is3D, long nailCount, string json)
    {
        Id = id;
        Name = name;
        Frame = frame;
        Is3D = is3D;
        NailCount = nailCount;
        Json = json;
    }

    public uint Id { get; }
    public string Name { get; }
    public uint Frame { get; }
    public bool Is3D { get; }
    public long NailCount { get; }
    public string Json { get; }

    // The name of the support the layout belongs to ("unknown" when the project has no such support).
    public string SupportName { get; init; } = string.Empty;

    // The offset of the layout on its support, in mm (X to the right, Y up), as layout.json stores it: 0 and 0 when absent.
    public (double X, double Y) Offset { get; init; } = (0, 0);

    // The outline of its support and its nails in a 32 px square, for a combo box: the nails are set when they are read.
    public Microsoft.UI.Xaml.Media.Geometry? Thumbnail { get; init; }

    private Microsoft.UI.Xaml.Media.Geometry? dots;

    public Microsoft.UI.Xaml.Media.Geometry? Dots
    {
        get => dots;
        set
        {
            dots = value;
            PropertyChanged?.Invoke(this, new System.ComponentModel.PropertyChangedEventArgs(nameof(Dots)));
        }
    }

    public event System.ComponentModel.PropertyChangedEventHandler? PropertyChanged;

    // The name, which is what a list or a combo box reads for the layout.
    public override string ToString() => Name;
}

// The parameters of a layout in compute.json ("layouts"), in mm. Stored is false when the project has no entry for it
// (the defaults are shown).
// MaxNails is the number of nails the layout allows (0: no maximum) and NailingAreaJson the shape parameters of the nailing area the
// nails must lie in (null: no nailing area). Outline is the "Combine with outline" member (false when the entry has none). Method is
// the interior placement (grid when the entry has none). Fill is the fill member (outline when the entry has none) and
// GridSpacingMm the grid_spacing_mm member (the default when the entry has none). All are optional members of the entry.
internal sealed record LayoutParams(double MinDistanceMm, double NailDiameterMm, bool Stored, int MaxNails = 0,
                                    string? NailingAreaJson = null, bool Outline = false, string Method = LayoutStore.MethodGrid,
                                    string Fill = LayoutStore.FillOutline, double GridSpacingMm = LayoutStore.DefaultGridSpacingMm);

// What the page asks to save: Existing is null for a layout that is not in the project yet.
// WritesNails false keeps the nails of the layout: the nails of the edit are ignored and nothing is staged for them. Only a
// save of a fixed nail set with a new run writes nails (spec 014). Outline is written as the outline member of the entry only
// when true. Method is written as the method member when it is not null, and null keeps the member as the entry holds it.
// Fill and GridSpacingMm are written as the fill and grid_spacing_mm members when they are not null, and null keeps them as the
// entry holds them. Offset is the offset of the layout in mm, set in the same edit; null keeps the offset the layout holds.
internal sealed record LayoutEdit(LayoutInfo? Existing, uint FrameId, string Name, NailSet Nails, double MinDistanceMm,
                                  double NailDiameterMm, int MaxNails = 0, string? NailingAreaJson = null, bool WritesNails = true,
                                  bool Outline = false, string? Method = null, string? Fill = null, double? GridSpacingMm = null,
                                  (double X, double Y)? Offset = null);

// The result of reading a nail table: the nails (null on a refusal), the issues of the backend (errors with their
// line, then warnings) and, on a refusal, the reason in one sentence.
internal sealed record ImportOutcome(bool Succeeded, NailSet? Nails, IReadOnlyList<SessionIssue> Issues, string Reason);

internal sealed class LayoutStore
{
    internal const string JobsEntry = "compute.json";
    internal const double DefaultMinDistanceMm = 2;
    internal const double DefaultNailDiameterMm = 1.2;
    // The interior placement of a layout (the method member of its entry): Delaunay, or the adaptive grid. Absent is grid.
    internal const string MethodDelaunay = "delaunay";
    internal const string MethodGrid = "grid";
    // The fill of a layout (the fill member of its entry): interior, or outline. Absent is outline.
    internal const string FillInterior = "interior";
    internal const string FillOutline = "outline";
    // The grid spacing of a layout in mm, when its entry has no grid_spacing_mm member.
    internal const double DefaultGridSpacingMm = 10;

    private const string Untouched = "The layout was not changed.";

    private readonly ProjectSession session;

    internal LayoutStore(ProjectSession session)
    {
        this.session = session;
    }

    // The identifier of the layout the last successful AddAsync made.
    internal uint LastAddedId { get; private set; }

    // ---- reading ----

    internal IReadOnlyList<FrameInfo> Frames()
    {
        var frames = new List<FrameInfo>();
        foreach ((uint id, string json) in ItemJsons(Native.KindFrame))
        {
            try
            {
                using JsonDocument document = JsonDocument.Parse(json);
                JsonElement root = document.RootElement;
                string name = root.TryGetProperty("name", out JsonElement n) && n.ValueKind == JsonValueKind.String
                    ? n.GetString() ?? string.Empty : string.Empty;
                bool is3D = root.TryGetProperty("kind", out JsonElement k) && k.ValueKind == JsonValueKind.String &&
                            k.GetString() == "3d";
                double width = 0;
                double height = 0;
                if (root.TryGetProperty("dimensions", out JsonElement dimensions) && dimensions.ValueKind == JsonValueKind.Object)
                {
                    if (dimensions.TryGetProperty("width_mm", out JsonElement w))
                        w.TryGetDouble(out width);
                    if (dimensions.TryGetProperty("height_mm", out JsonElement h))
                        h.TryGetDouble(out height);
                }
                var outline = new List<double>();
                if (root.TryGetProperty("outline", out JsonElement o) && o.ValueKind == JsonValueKind.Object &&
                    o.TryGetProperty("polyline", out JsonElement polyline) && polyline.ValueKind == JsonValueKind.Array)
                {
                    foreach (JsonElement point in polyline.EnumerateArray())
                    {
                        if (point.ValueKind == JsonValueKind.Array && point.GetArrayLength() >= 2 &&
                            point[0].TryGetDouble(out double x) && point[1].TryGetDouble(out double y))
                        {
                            outline.Add(x);
                            outline.Add(y);
                        }
                    }
                }
                string? colour = root.TryGetProperty("background", out JsonElement b) && b.ValueKind == JsonValueKind.String
                    ? b.GetString() : null;
                string background = Prototype.SupportStore.NormaliseColour(colour) ?? Prototype.SupportStore.DefaultBackground;
                frames.Add(new FrameInfo(id, name, is3D, width, height, outline.ToArray(), background, json));
            }
            catch (JsonException)
            {
                // an unreadable frame is not listed
            }
        }
        return frames;
    }

    // The layouts in display order. A layout whose frame is 3D, or unknown, is read-only.
    internal IReadOnlyList<LayoutInfo> Layouts(IReadOnlyList<FrameInfo> frames)
    {
        var layouts = new List<LayoutInfo>();
        foreach ((uint id, string json) in ItemJsons(Native.KindLayout))
        {
            try
            {
                using JsonDocument document = JsonDocument.Parse(json);
                JsonElement root = document.RootElement;
                string name = root.TryGetProperty("name", out JsonElement n) && n.ValueKind == JsonValueKind.String
                    ? n.GetString() ?? string.Empty : string.Empty;
                uint frame = root.TryGetProperty("frame", out JsonElement f) && f.TryGetUInt32(out uint value) ? value : 0;
                long count = root.TryGetProperty("nail_count", out JsonElement c) && c.TryGetInt64(out long total) ? total : 0;
                (double x, double y) = ParseOffset(root);
                FrameInfo? support = frames.Find(frame);
                layouts.Add(new LayoutInfo(id, name, frame, support == null || support.Is3D, count, json)
                {
                    Thumbnail = support == null ? null : Prototype.LayoutDrawing.Outline(support, 32),
                    SupportName = support?.Name ?? "unknown",
                    Offset = (x, y),
                });
            }
            catch (JsonException)
            {
                // an unreadable layout is not listed
            }
        }
        return layouts;
    }

    // The offset of a layout as the project holds it now, in mm (0 and 0 when the layout is not found).
    internal (double X, double Y) OffsetOf(uint layout)
    {
        foreach ((uint id, string json) in ItemJsons(Native.KindLayout))
        {
            if (id != layout)
                continue;
            using JsonDocument document = JsonDocument.Parse(json);
            return ParseOffset(document.RootElement);
        }
        return (0, 0);
    }

    private static (double X, double Y) ParseOffset(JsonElement item)
    {
        double x = item.TryGetProperty("x_mm", out JsonElement xe) && xe.TryGetDouble(out double xMm) ? xMm : 0;
        double y = item.TryGetProperty("y_mm", out JsonElement ye) && ye.TryGetDouble(out double yMm) ? yMm : 0;
        return (x, y);
    }

    // The parameters of a layout from compute.json (the staged text when this session set it), or the defaults.
    internal LayoutParams ParamsOf(uint layout) => ParseParams(session.ReadEntry(JobsEntry), layout);

    // The same, with the read of compute.json off the UI thread (it can be large).
    internal async Task<LayoutParams> ParamsOfAsync(uint layout) =>
        ParseParams(await session.ReadEntryAsync(JobsEntry), layout);

    internal static LayoutParams ParseParams(byte[]? bytes, uint layout)
    {
        double min = DefaultMinDistanceMm;
        double diameter = DefaultNailDiameterMm;
        bool stored = false;
        int maxNails = 0;
        string? nailingArea = null;
        bool outline = false;
        string method = MethodGrid;
        string fill = FillOutline;
        double gridSpacing = DefaultGridSpacingMm;
        if (bytes != null)
        {
            try
            {
                using JsonDocument document = JsonDocument.Parse(bytes);
                if (document.RootElement.ValueKind == JsonValueKind.Object &&
                    document.RootElement.TryGetProperty("layouts", out JsonElement layouts) &&
                    layouts.ValueKind == JsonValueKind.Object &&
                    layouts.TryGetProperty(layout.ToString(CultureInfo.InvariantCulture), out JsonElement entry) &&
                    entry.ValueKind == JsonValueKind.Object)
                {
                    if (entry.TryGetProperty("min_distance_mm", out JsonElement m) && m.TryGetDouble(out double mm))
                    {
                        min = mm;
                        stored = true;
                    }
                    if (entry.TryGetProperty("nail_diameter_mm", out JsonElement d) && d.TryGetDouble(out double dm))
                    {
                        diameter = dm;
                        stored = true;
                    }
                    if (entry.TryGetProperty("max_nails", out JsonElement mx) && mx.TryGetInt32(out int max))
                        maxNails = max;
                    if (entry.TryGetProperty("shape", out JsonElement sh) && sh.ValueKind == JsonValueKind.Object)
                        nailingArea = sh.GetRawText();
                    outline = entry.TryGetProperty("outline", out JsonElement ol) && ol.ValueKind == JsonValueKind.True;
                    method = entry.TryGetProperty("method", out JsonElement me) && me.ValueKind == JsonValueKind.String &&
                             me.GetString() == MethodDelaunay ? MethodDelaunay : MethodGrid;
                    fill = entry.TryGetProperty("fill", out JsonElement fl) && fl.ValueKind == JsonValueKind.String &&
                           fl.GetString() == FillInterior ? FillInterior : FillOutline;
                    if (entry.TryGetProperty("grid_spacing_mm", out JsonElement gs) && gs.TryGetDouble(out double grid) && grid > 0)
                        gridSpacing = grid;
                }
            }
            catch (JsonException)
            {
                // an unreadable entry shows the defaults
            }
        }
        return new LayoutParams(min, diameter, stored, maxNails, nailingArea, outline, method, fill, gridSpacing);
    }

    // The nails of a layout as a private copy to edit, or null when they cannot be read. A layout this session
    // changed comes from the session's staged copy; any other from the reader, in ranges, on a worker thread.
    internal async Task<NailSet?> OpenNailsAsync(uint layout)
    {
        NailSet? known = session.StagedNailsOf(layout);
        if (known != null)
            return known.Clone();
        nint reader = session.ReaderHandle;
        if (reader == 0)
            return null;
        return await Task.Run(() =>
        {
            lock (BlockSources.ReaderLock)
                return session.ReaderHandle == reader ? NailSet.FromReader(reader, layout) : null;
        });
    }

    // ---- changes ----

    // Sets the offset of a layout on its support, in mm (X to the right, Y up), through loomora_editor_layout_set_offset.
    // The caller checks the position first (the containment of the nails); the backend refuses a value that is not finite
    // and a layout that does not exist.
    internal async Task<SessionResult> SetOffset(uint layoutId, double xMm, double yMm)
    {
        SessionResult set = await session.EditAsync(handle => Native.EditorLayoutSetOffset(handle, layoutId, xMm, yMm));
        return set.Succeeded ? set : WithUnchanged(set, "The layout was not moved.");
    }

    // Adds a layout (or saves the changes of an existing one). Every step that can be refused is made before
    // another is staged, as far as the backend lets it be checked; a refusal after the first step undoes it.
    internal async Task<SessionResult> SaveAsync(XamlRoot root, LayoutEdit edit)
    {
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        // A save that writes no nails carries none: the nails of the layout are left as they are.
        using NailSet? none = edit.WritesNails ? null : NailSet.Empty();
        if (none != null)
            edit = edit with { Nails = none };
        // The nails against the nailing area and the maximum of the layout, by the backend, before anything is staged. The maximum is
        // the number a computation places and what the table may grow to: lowering it below the nails a layout already holds
        // is allowed (the next computation replaces them), adding nails beyond it is not.
        bool grows = edit.Existing == null || edit.Nails.Count > edit.Existing.NailCount;
        string? outside = ImportBackend.CheckLimits(edit.Nails, edit.NailingAreaJson, grows ? edit.MaxNails : 0);
        if (outside != null)
            return SessionResult.Fail(Native.ErrInvalidItem, outside, Untouched);
        return edit.Existing == null ? await AddAsync(edit) : await SaveExistingAsync(root, edit, edit.Existing);
    }

    private async Task<SessionResult> AddAsync(LayoutEdit edit)
    {
        string json = new JsonObject { ["name"] = edit.Name }.ToJsonString();
        uint id = 0;
        NailSet nails = edit.Nails;
        SessionResult added = await session.EditAsync(handle =>
        {
            int rc = LayoutBackend.AddLayout(handle, edit.FrameId, json, nails, out uint made);
            id = made;
            return rc;
        });
        if (!added.Succeeded)
            return WithUnchanged(added, "The layout was not added.");

        // The parameters and the labels are checked against the layout that now exists; a refusal removes it again.
        SessionResult? refused = null;
        JobsCheck? check = null;
        string? jobs = BuildJobs(id, edit, out string jobsProblem);
        if (jobs == null)
        {
            refused = SessionResult.Fail(Native.ErrInvalidItem, jobsProblem, string.Empty);
        }
        else
        {
            check = await session.CheckJobsAsync(jobs);
            if (!check.Succeeded)
                refused = SessionResult.Fail(Native.ErrInvalidItem, check.Message, string.Empty);
        }
        if (refused == null)
            refused = await MoveOffsetAsync(id, edit.Offset);
        if (refused == null)
            refused = await SetLabelsAsync(id, nails.LabelChanges());
        if (refused != null)
        {
            await session.EditAsync(handle => Native.EditorRemoveItem(handle, Native.KindLayout, id, 0));
            return SessionResult.Fail(refused.Code, refused.Reason, "The layout was not added.");
        }
        SessionResult stored = await session.SetComputeAsync(check!.Normalised);
        if (!stored.Succeeded)
        {
            await session.EditAsync(handle => Native.EditorRemoveItem(handle, Native.KindLayout, id, 0));
            return WithUnchanged(stored, "The layout was not added.");
        }
        nails.MarkCommitted();
        session.StageNails(id, nails);
        LastAddedId = id;
        return SessionResult.Ok();
    }

    private async Task<SessionResult> SaveExistingAsync(XamlRoot root, LayoutEdit edit, LayoutInfo existing)
    {
        // 1. The parameters: checked first, nothing is staged yet.
        LayoutParams current = ParamsOf(existing.Id);
        // A save that gives the fill or the grid spacing writes the parameters, so both members are stored even at their defaults.
        bool paramsChanged = edit.Fill != null || edit.GridSpacingMm != null ||
                             edit.MinDistanceMm != current.MinDistanceMm || edit.NailDiameterMm != current.NailDiameterMm ||
                             edit.MaxNails != current.MaxNails || !SameNailingArea(edit.NailingAreaJson, current.NailingAreaJson) ||
                             edit.Outline != current.Outline || (edit.Method != null && edit.Method != current.Method);
        byte[]? normalisedJobs = null;
        if (paramsChanged)
        {
            string? jobs = BuildJobs(existing.Id, edit, out string problem);
            if (jobs == null)
                return SessionResult.Fail(Native.ErrInvalidItem, problem, Untouched);
            JobsCheck check = await session.CheckJobsAsync(jobs);
            if (!check.Succeeded)
                return SessionResult.Fail(Native.ErrInvalidItem, check.Message, Untouched);
            normalisedJobs = check.Normalised;
        }

        // 2. The name (never has dependents; it is undone when the nails are then refused or cancelled).
        bool nameChanged = edit.Name != existing.Name;
        if (nameChanged)
        {
            string renamed = WithName(existing.Json, edit.Name);
            SessionResult named = await DependentsDialog.EditAsync(root, session,
                (handle, confirm) => Native.EditorReplaceItem(handle, Native.KindLayout, existing.Id, renamed, confirm),
                Native.KindLayout, existing.Id, DependentsChange.Change,
                "Renaming fixed nail set \"" + existing.Name + "\"");
            if (!named.Succeeded)
                return WithUnchanged(named, Untouched);
        }

        // 3. The nails: replaced as a whole; the dependents dialog asks first when results use the layout.
        NailSet nails = edit.Nails;
        if (nails.NailsChanged)
        {
            // A nail removed from a layout a run uses asks first (FR-015): refused, the nails are kept; confirmed, the run
            // is stopped before the removal.
            bool removesUsedNail = nails.NailRemoved && PathComputationSession.Shared.Uses(Native.KindLayout, existing.Id);
            SessionResult replaced;
            if (removesUsedNail && !await RunPrompt.ConfirmStopAsync(root,
                    "A nail of the layout \"" + edit.Name + "\" is removed, and a computation is running that uses it.",
                    "Stop and remove"))
                replaced = SessionResult.Fail(Native.ErrCancelled, "The change was cancelled.", Untouched);
            else
            {
                if (removesUsedNail)
                    await PathComputationSession.Shared.StopAndDiscardAsync();
                replaced = await DependentsDialog.EditAsync(root, session,
                    (handle, confirm) => LayoutBackend.ReplaceNails(handle, existing.Id, nails, confirm),
                    Native.KindLayout, existing.Id, DependentsChange.Change,
                    "Changing the nails of the layout \"" + edit.Name + "\"");
            }
            if (!replaced.Succeeded)
            {
                if (nameChanged)
                    await session.EditAsync(handle =>
                        Native.EditorReplaceItem(handle, Native.KindLayout, existing.Id, existing.Json, 0));
                return WithUnchanged(replaced, Untouched);
            }
        }

        const string NailsKept = "The nails were saved, but the rest of the layout was not.";
        SessionResult? failure = null;

        // 4. The labels, the parameters and the offset: the nails are in the project now, so a refusal here keeps them.
        if (failure == null)
            failure = await SetLabelsAsync(existing.Id, nails.LabelChanges());
        if (failure == null && normalisedJobs != null)
        {
            SessionResult stored = await session.SetComputeAsync(normalisedJobs);
            if (!stored.Succeeded)
                failure = stored;
        }
        if (failure == null && edit.Offset is { } offset && offset != existing.Offset)
            failure = await MoveOffsetAsync(existing.Id, offset);
        // The staged nails of a layout are its own nails: a save that writes none stages nothing.
        if (edit.WritesNails)
        {
            nails.MarkCommitted();
            session.StageNails(existing.Id, nails);
        }
        return failure == null ? SessionResult.Ok() : WithUnchanged(failure, edit.WritesNails ? NailsKept : Untouched);
    }

    // Sets the offset of a layout when an edit gives one. Null when none is given or the offset is set.
    private async Task<SessionResult?> MoveOffsetAsync(uint layout, (double X, double Y)? offset)
    {
        if (offset is not { } target)
            return null;
        SessionResult moved = await SetOffset(layout, target.X, target.Y);
        return moved.Succeeded ? null : moved;
    }

    // Removes a fixed nail set (a layout); the dependents dialog lists the Strings and the results that go with it.
    internal async Task<SessionResult> RemoveAsync(XamlRoot root, LayoutInfo layout)
    {
        string name = "fixed nail set \"" + layout.Name + "\"";
        SessionResult removed = await DependentsDialog.EditAsync(root, session,
            (handle, confirm) => Native.EditorRemoveItem(handle, Native.KindLayout, layout.Id, confirm),
            Native.KindLayout, layout.Id, DependentsChange.Remove, "Removing " + name, "Remove " + name + "?");
        if (removed.Succeeded)
            session.DropNails(layout.Id);
        return removed;
    }

    // ---- import ----

    // The formats of the import by file type; 0 for a file type that is not one.
    internal static int FormatOf(string path)
    {
        switch (Path.GetExtension(path).ToLowerInvariant())
        {
            case ".csv": return Native.NailsCsv;
            case ".tsv": return Native.NailsTsv;
            case ".json": return Native.NailsJson;
            case ".svg": return Native.NailsSvg;
            case ".dxf": return Native.NailsDxf;
            default: return 0;
        }
    }

    // Reads the file into a buffer (the library never opens a path), imports it as `format` and checks the nails
    // against the support (loomora_nails_import, then loomora_nails_validate). All or nothing: on any error the
    // outcome has no nails and lists the errors with their line and reason.
    internal async Task<ImportOutcome> ImportAsync(string path, int format, FrameInfo frame, double minDistanceMm)
    {
        byte[] data;
        try
        {
            data = await File.ReadAllBytesAsync(path);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException || e is ArgumentException ||
                                  e is NotSupportedException)
        {
            return new ImportOutcome(false, null, Array.Empty<SessionIssue>(),
                "The file could not be read: " + e.Message);
        }
        return await Task.Run(() => ImportBackend.Import(format, data, frame.Json, minDistanceMm));
    }

    // ---- internals ----

    private void Stage(uint layout, NailSet nails) => session.StageNails(layout, nails);

    private void DropStaged(uint layout) => session.DropNails(layout);

    // The labels that changed, in one editor call (a label never has dependents).
    private async Task<SessionResult?> SetLabelsAsync(uint layout, List<(uint Id, string Label)> changes)
    {
        if (changes.Count == 0)
            return null;
        SessionResult result = await session.EditAsync(handle => LayoutBackend.SetLabels(handle, layout, changes));
        return result.Succeeded ? null : result;
    }

    // The compute.json text with the parameters of the layout set; null (and the reason) when the current text cannot
    // be read, which is never overwritten.
    private string? BuildJobs(uint layout, LayoutEdit edit, out string problem)
    {
        double minDistance = edit.MinDistanceMm;
        double diameter = edit.NailDiameterMm;
        problem = string.Empty;
        if (!double.IsFinite(minDistance))
        {
            problem = "Minimum distance (mm) must be a finite number.";
            return null;
        }
        if (!double.IsFinite(diameter))
        {
            problem = "Nail diameter (mm) must be a finite number.";
            return null;
        }
        JsonObject root;
        byte[]? bytes = session.ReadEntry(JobsEntry);
        if (bytes == null)
        {
            root = new JsonObject { ["version"] = 1 };
        }
        else
        {
            try
            {
                root = JsonNode.Parse(bytes) as JsonObject ?? throw new JsonException();
            }
            catch (JsonException)
            {
                problem = "The compute parameters of the project (" + JobsEntry + ") could not be read, so they were not changed.";
                return null;
            }
        }
        JsonObject layouts = root["layouts"] as JsonObject ?? new JsonObject();
        root["layouts"] = layouts;
        string key = layout.ToString(CultureInfo.InvariantCulture);
        JsonObject entry = layouts[key] as JsonObject ?? new JsonObject();
        WriteParams(entry, edit);
        layouts[key] = entry;
        return root.ToJsonString();
    }

    // Writes the parameters of an edit into the entry of a layout (its members in compute.json "layouts"). An optional member the
    // edit gives no value for is removed, except the method, the fill and the grid spacing, which null keeps as the entry holds them.
    internal static void WriteParams(JsonObject entry, LayoutEdit edit)
    {
        entry["min_distance_mm"] = edit.MinDistanceMm;
        entry["nail_diameter_mm"] = edit.NailDiameterMm;
        if (edit.MaxNails > 0)
            entry["max_nails"] = edit.MaxNails;
        else
            entry.Remove("max_nails");
        if (edit.NailingAreaJson != null && JsonNode.Parse(edit.NailingAreaJson) is JsonObject nailingArea)
            entry["shape"] = nailingArea;
        else
            entry.Remove("shape");
        if (edit.Outline)
            entry["outline"] = true;
        else
            entry.Remove("outline");
        if (edit.Method is { } method)
            entry["method"] = method;
        if (edit.Fill is { } fill)
            entry["fill"] = fill;
        if (edit.GridSpacingMm is { } gridSpacing)
            entry["grid_spacing_mm"] = gridSpacing;
    }

    // Whether two nailing areas are the same JSON value (null: no nailing area), whatever the spacing of their text.
    private static bool SameNailingArea(string? a, string? b)
    {
        if (a == null || b == null)
            return a == b;
        try
        {
            return JsonNode.DeepEquals(JsonNode.Parse(a), JsonNode.Parse(b));
        }
        catch (JsonException)
        {
            return false;
        }
    }

    private static string WithName(string json, string name)
    {
        JsonObject item = JsonNode.Parse(json) as JsonObject ?? new JsonObject();
        item["name"] = name;
        return item.ToJsonString();
    }

    private static SessionResult WithUnchanged(SessionResult result, string unchanged) =>
        SessionResult.Fail(result.Code, result.Reason, unchanged, result.Issues);

    // The items of a kind with their JSON, in display order: from the editor when there is one (it holds what was
    // staged), else from the reader.
    private List<(uint Id, string Json)> ItemJsons(int kind)
    {
        var list = new List<(uint, string)>();
        if (session.EditorHandle != 0)
        {
            byte[]? array = LayoutBackend.EditorItems(session.EditorHandle, kind);
            if (array == null)
                return list;
            try
            {
                using JsonDocument document = JsonDocument.Parse(array);
                if (document.RootElement.ValueKind != JsonValueKind.Array)
                    return list;
                foreach (JsonElement item in document.RootElement.EnumerateArray())
                    if (item.ValueKind == JsonValueKind.Object && item.TryGetProperty("id", out JsonElement id) &&
                        id.TryGetUInt32(out uint value))
                        list.Add((value, item.GetRawText()));
            }
            catch (JsonException)
            {
                // an unreadable list is shown as empty
            }
            return list;
        }
        foreach (uint id in session.Items(kind))
        {
            byte[]? bytes = LayoutBackend.ReaderItem(session.ReaderHandle, kind, id);
            if (bytes != null)
                list.Add((id, Encoding.UTF8.GetString(bytes)));
        }
        return list;
    }
}

internal static class FrameListExtensions
{
    internal static FrameInfo? Find(this IReadOnlyList<FrameInfo> frames, uint id)
    {
        foreach (FrameInfo frame in frames)
            if (frame.Id == id)
                return frame;
        return null;
    }
}

// The calls into Native.cs of the layout store: unsafe code kept out of the async methods.
internal static unsafe partial class LayoutBackend
{
    internal static byte[]? EditorItems(nint editor, int kind) =>
        TwoCalls((buffer, capacity) => Native.EditorItemsJson(editor, kind, buffer, capacity));

    internal static byte[]? ReaderItem(nint reader, int kind, uint id) =>
        reader == 0 ? null : TwoCalls((buffer, capacity) => Native.ProjectItemJson(reader, kind, id, buffer, capacity));

    internal static int AddLayout(nint editor, uint frame, string json, NailSet nails, out uint id) =>
        Native.EditorAddLayout(editor, frame, json, nails.Pointer, (nuint)nails.Count, out id);

    internal static int ReplaceNails(nint editor, uint layout, NailSet nails, int confirmDependents) =>
        Native.EditorReplaceLayoutNails(editor, layout, nails.Pointer, (nuint)nails.Count, confirmDependents);

    // Sets the labels in order; the first refusal stops and is returned (the labels before it stay set).
    internal static int SetLabels(nint editor, uint layout, List<(uint Id, string Label)> changes)
    {
        foreach ((uint id, string label) in changes)
        {
            int rc = Native.EditorLayoutSetLabel(editor, layout, id, label.Length == 0 ? null : label);
            if (rc != 0)
                return rc;
        }
        return 0;
    }

    private delegate long ByteReader(byte* buffer, nuint capacity);

    private static byte[]? TwoCalls(ByteReader read)
    {
        long needed = read(null, 0);
        if (needed < 0)
            return null;
        var bytes = new byte[needed];
        if (needed == 0)
            return bytes;
        fixed (byte* pointer = bytes)
        {
            long written = read(pointer, (nuint)bytes.Length);
            return written == needed ? bytes : null;
        }
    }
}

internal static unsafe class ImportBackend
{
    // The first refusal of the backend for these nails against the nailing area and the maximum of a layout, or null when they
    // keep to them (loomora_nails_check_limits).
    internal static string? CheckLimits(NailSet nails, string? nailingAreaJson, int maxNails)
    {
        if (nailingAreaJson == null && maxNails <= 0)
            return null;
        int rc = Native.NailsCheckLimits(nails.Pointer, (nuint)nails.Count, nailingAreaJson, (uint)Math.Max(0, maxNails), out nint report);
        List<SessionIssue> issues = ProjectBackend.TakeReport(report);
        if (rc == 0)
            return null;
        SessionIssue? first = issues.Find(i => i.IsError && i.Message.Length > 0);
        return first != null ? first.Message : ProjectSession.CodeText(rc);
    }

    internal static ImportOutcome Import(int format, byte[] data, string frameJson, double minDistanceMm)
    {
        nint list;
        nint report;
        int rc;
        fixed (byte* pointer = data.Length > 0 ? data : new byte[1])
            rc = Native.NailsImport(format, pointer, (nuint)data.Length, frameJson, out list, out report);
        List<SessionIssue> issues = ProjectBackend.TakeReport(report);
        if (rc != 0)
        {
            if (list != 0)
                Native.NailListFree(list);
            return Refused(rc, issues);
        }

        NailSet? nails = NailSet.FromList(list);
        Native.NailListFree(list);
        if (nails == null)
            return new ImportOutcome(false, null, issues, ProjectSession.CodeText(Native.ErrNoMemory));

        // The same nails checked again, with the minimum distance of the layout (a close pair is a warning).
        int validated = Native.NailsValidate(nails.Pointer, (nuint)nails.Count, frameJson, minDistanceMm, out nint second);
        List<SessionIssue> checkIssues = ProjectBackend.TakeReport(second);
        if (validated != 0)
        {
            nails.Dispose();
            return Refused(validated, checkIssues);
        }
        issues.AddRange(checkIssues);
        return new ImportOutcome(true, nails, issues, string.Empty);
    }

    // Errors first, with their line; the reason is the first one.
    private static ImportOutcome Refused(int code, List<SessionIssue> issues)
    {
        issues.Sort((a, b) => b.Severity.CompareTo(a.Severity));
        SessionIssue? first = issues.Find(i => i.IsError && i.Message.Length > 0);
        string reason = first != null ? first.Message : ProjectSession.CodeText(code);
        return new ImportOutcome(false, null, issues, reason);
    }
}
