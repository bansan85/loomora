// The session of the Nails page (ADR 0044, contracts/nails-page.md). The page holds no rule: the availability of a fill,
// its refusals and its storage are decided here and by the core. A nailing-area-only fill (outline, grid) stores its nails in the
// nailing area. A picture-dependent fill (edge, density, motif, mesh with contours) returns its nails in memory and stores none.
// Fills are named as in tasks.md section A: a grid is the mesh placement without contours.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

// A nailing area of a support: Id is the layout, UseCount the number of compositions that use it.
internal sealed record NailingAreaSummary(int Id, string Name, int FrameId, double OffsetXmm, double OffsetYmm, int UseCount);

// A composition of a support. Fill is the UI name of its fill, or empty when it holds none. ImageId is null when the
// composition has no picture. Count and Seed are null when it holds no fill. DiameterMm and MinDistanceMm come from its nailing area.
internal sealed record CompositionSummary(int Id, string Name, int FrameId, int LayoutId, int? ImageId, string Fill, bool Dependent,
                                          int? Count, double DiameterMm, double MinDistanceMm, double Brightness, string? Seed,
                                          string? DensityMethod, string? MotifPattern);

// One fill for a picture type. Reason is empty when the fill is allowed, else the refusal shown beside it.
internal sealed record FillAvailability(string Fill, bool Allowed, string Reason, bool Dependent);

// The outcome of a run. Report is the text shown to the person (or the refusal). Nails are a copy of the placed nails.
// Stored tells whether the nails were written to the nailing area.
internal sealed record FillRunResult(bool Succeeded, string Report, IReadOnlyList<Native.LoomoraNail> Nails, bool Stored);

// The outcome of a save. Message is empty on success, else the reason, with the unchanged state when there is one.
internal sealed record SaveResult(bool Succeeded, string Message);

// The values of a nailing area as the page shows them. Id is null for a new nailing area. Shape is one of the shape tokens of
// NailsSession.NailingAreaShapes. WidthMm is the diameter of a circle and the side of a square.
internal sealed record NailingAreaDraft(int? Id, int FrameId, string Name, string Shape, double WidthMm, double HeightMm,
                                 double OffsetXmm, double OffsetYmm, double MinDistanceMm);

// The values of a composition as the page shows them. Fill is the UI name of section A of tasks.md. The picture type is read
// from the image, not from this draft. DensityMethod follows the names of ComputeNailsParams. MotifPattern and MotifStepMm
// are read for a motif fill only. Seed is 16 lowercase hexadecimal digits, drawn once by the page when the composition is created.
// Name is null when the caller keeps the default name. Geometry and Adjustments are the picture of the composition (null when
// the composition has no picture).
internal sealed record CompositionDraft(int? Id, int FrameId, int LayoutId, int? ImageId, string Fill, string DensityMethod,
                                        string MotifPattern, double GridSpacingMm, double MotifStepMm, int Count,
                                        double DiameterMm, double MinDistanceMm, double Brightness, string Seed,
                                        string? Name = null, CompositionGeometry? Geometry = null,
                                        CompositionAdjustments? Adjustments = null);

// The Nails page session. Placement, offset checks and storage go through the existing native calls (the files each method
// uses). The fill table is the native one (loomora_fill_check).
internal sealed class NailsSession
{
    // The UI names of the fills, in the order of the page.
    private static readonly string[] FillNames = { "outline", "grid", "edge", "density", "motif", "mesh" };

    // The shape tokens of a nailing area, in the order of the support picker (SupportStore). The CSV coordinates token (free) is listed
    // for the page, which disables it: this version cannot read a CSV file.
    internal static readonly string[] NailingAreaShapes =
    {
        "circle", "ellipse", "rectangle", "square", "regular_polygon", "heart", "drop", "star", "clover", "crescent",
        "free",
    };

    // The shape module's name of each token that a nailing area can be drawn with (the free token is refused).
    private static readonly Dictionary<string, string> ShapeNames = new Dictionary<string, string>
    {
        ["circle"] = "Circle",
        ["ellipse"] = "Ellipse",
        ["rectangle"] = "Rectangle",
        ["square"] = "Square",
        ["regular_polygon"] = "Regular polygon",
        ["heart"] = "Heart",
        ["drop"] = "Drop",
        ["star"] = "Star",
        ["clover"] = "Clover",
        ["crescent"] = "Crescent moon",
    };

    // The core refuses a composition name that another composition uses with this code (or its text). The page shows the text below.
    private const string DuplicateNameCode = "composition.duplicate_name";
    private const string DuplicateNameText = "The name is already used in the project.";
    private const string DefaultComputedName = "Computed nails";
    // The refusal of a draft whose fill is not one of the six (an empty fill included): the native fill check would throw for it.
    private const string NoFillReason = "Choose a fill: outline, grid, edge, density, motif or mesh.";
    // The size of the buffer the native fill check writes its reason to (NUL-terminated, truncated to this size).
    private const int ReasonCapacity = 256;

    private readonly ProjectSession session;
    private readonly XamlRoot root;
    private readonly LayoutStore store;

    // The dialogs of the changes (dependents) are shown on `root`.
    internal NailsSession(ProjectSession session, XamlRoot root)
    {
        this.session = session;
        this.root = root;
        store = new LayoutStore(session);
    }

    // ---- reading ----

    // The nailing areas of a support, in display order. UseCount counts the compositions that name the nailing area.
    public IReadOnlyList<NailingAreaSummary> NailingAreasOf(int frameId)
    {
        IReadOnlyList<CompositionParams> compositions = JobsEntry.Compositions(session);
        var nailingAreas = new List<NailingAreaSummary>();
        foreach (LayoutInfo layout in AllLayouts())
        {
            if ((int)layout.Frame != frameId)
                continue;
            int uses = compositions.Count(c => c.Layout == layout.Id);
            nailingAreas.Add(new NailingAreaSummary((int)layout.Id, layout.Name, (int)layout.Frame, layout.Offset.X, layout.Offset.Y, uses));
        }
        return nailingAreas;
    }

    // The compositions of a support, in the order of the file. Fill is empty when the composition holds no fill.
    public IReadOnlyList<CompositionSummary> CompositionsOf(int frameId)
    {
        var list = new List<CompositionSummary>();
        foreach (CompositionParams composition in JobsEntry.Compositions(session))
        {
            if ((int)composition.Frame != frameId)
                continue;
            ComputeNailsParams? fill = JobsEntry.CompositionFill(session, composition);
            LayoutParams nailingArea = store.ParamsOf(composition.Layout);
            string name = fill == null ? string.Empty : FillOf(fill);
            list.Add(new CompositionSummary((int)(composition.Id ?? 0u), composition.Name, (int)composition.Frame,
                                            (int)composition.Layout, composition.Image == 0 ? null : (int?)composition.Image,
                                            name, IsDependent(name), fill?.Count, nailingArea.NailDiameterMm, nailingArea.MinDistanceMm,
                                            composition.Adjustments.Brightness, fill?.Seed, fill?.DensityMethod,
                                            fill?.Motif == null ? null : MotifPatternOf(fill.Motif)));
        }
        return list;
    }

    // The six fills for a picture type: "photograph", "solid_shapes" or "none". Throws for any other type (a caller error).
    public IReadOnlyList<FillAvailability> FillsFor(string pictureType)
    {
        var fills = new List<FillAvailability>();
        foreach (string fill in FillNames)
        {
            (bool allowed, string reason) = CheckFill(pictureType, fill);
            fills.Add(new FillAvailability(fill, allowed, reason, IsDependent(fill)));
        }
        return fills;
    }

    // ---- changes ----

    // Computes the nails of the draft with the placement run. A nailing-area-only fill replaces the nails of its nailing area. A dependent fill
    // returns its nails and stores none: a Compute path request runs it again (WithRunNailsAsync). A refused run returns
    // Succeeded false with the reason in Report.
    public async Task<FillRunResult> RunFillAsync(CompositionDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (!FillNames.Contains(draft.Fill))
            return Refused(NoFillReason);
        string? picture = PictureTypeOf(draft.ImageId);
        if (picture == null)
            return Refused("The picture type of the image cannot be read.");
        (bool allowed, string reason) = CheckFill(picture, draft.Fill);
        if (!allowed)
            return Refused(reason);
        LayoutInfo? nailingArea = LayoutOf(draft.LayoutId);
        FrameInfo? frame = FrameOf(draft.FrameId);
        if (nailingArea == null || frame == null)
            return Refused("The support or the nailing area is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return Refused(Text(ensured));

        bool dependent = IsDependent(draft.Fill);
        LayoutParams runParams = (await store.ParamsOfAsync((uint)draft.LayoutId)) with
        {
            MinDistanceMm = draft.MinDistanceMm,
            NailDiameterMm = draft.DiameterMm,
        };
        PlacementRequest request = await RequestAsync(draft, frame, runParams, dependent);
        PlacementAnswer check = PlacementBackend.Validate(session.EditorHandle, request);
        if (!check.Passed)
            return Refused(check.Message);
        PlacementRunOutcome outcome = await session.RunPlacementAsync(request, null, ct);
        if (!outcome.Succeeded)
            return Refused(RunRefusal(outcome));

        using NailSet nails = outcome.Nails!;
        string report = outcome.Report!.Text(ComputedNameOf(nailingArea));
        IReadOnlyList<Native.LoomoraNail> copy = CopyOf(nails);
        if (dependent)
            return new FillRunResult(true, report, copy, false);
        if (nails.Count == 0)
            return new FillRunResult(true, report, copy, false);

        nails.MarkReplaced(nailingArea.NailCount > 0);
        SessionResult saved = await store.SaveAsync(root, new LayoutEdit(nailingArea, nailingArea.Frame, nailingArea.Name, nails,
            runParams.MinDistanceMm, runParams.NailDiameterMm, runParams.MaxNails, runParams.NailingAreaJson, ClearsMotif: true));
        if (!saved.Succeeded)
            return new FillRunResult(false, Text(saved), copy, false);
        Prototype.LayoutDrawing.Forget(nailingArea.Id);
        return new FillRunResult(true, report, copy, true);
    }

    // Creates or changes a nailing area. The nails of the nailing area are not written here (WritesNails false). The offset is checked
    // against the nails of the nailing area (CompositionFit) before it is set.
    public async Task<SaveResult> SaveNailingAreaAsync(NailingAreaDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        Prototype.ShapeSpec? spec = ShapeOf(draft);
        if (spec == null)
            return new SaveResult(false, "This nailing area shape is not available in this version.");
        LayoutInfo? existing = draft.Id is int id ? LayoutOf(id) : null;
        if (draft.Id != null && existing == null)
            return new SaveResult(false, "The nailing area is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));
        var offset = new CompositionPoint(draft.OffsetXmm, draft.OffsetYmm);
        if (existing != null && RefusedOffset((uint)draft.FrameId, existing.Id, offset) is SaveResult refusal)
            return refusal;

        LayoutParams current = await store.ParamsOfAsync(existing?.Id ?? 0u);
        using NailSet none = NailSet.Empty();
        SessionResult saved = await store.SaveAsync(root, new LayoutEdit(existing, (uint)draft.FrameId, draft.Name, none,
            draft.MinDistanceMm, current.NailDiameterMm, current.MaxNails, Prototype.SupportStore.ShapeJson(spec, null),
            WritesNails: false));
        if (!saved.Succeeded)
            return new SaveResult(false, Text(saved));
        uint layoutId = existing?.Id ?? store.LastAddedId;
        return await MoveNailingAreaAsync((uint)draft.FrameId, layoutId, offset);
    }

    // Saves a composition and its fill: its entry in compositions, then its fill (section H). The nails are not stored here.
    public async Task<SaveResult> SaveCompositionAsync(CompositionDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (!FillNames.Contains(draft.Fill))
            return new SaveResult(false, NoFillReason);
        string? picture = PictureTypeOf(draft.ImageId);
        if (picture == null)
            return new SaveResult(false, "The picture type of the image cannot be read.");
        (bool allowed, string reason) = CheckFill(picture, draft.Fill);
        if (!allowed)
            return new SaveResult(false, reason);
        LayoutInfo? nailingArea = LayoutOf(draft.LayoutId);
        if (nailingArea == null)
            return new SaveResult(false, "The nailing area is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));

        string name = draft.Name ?? nailingArea.Name + " " + draft.Fill;
        (SessionResult saved, string? problem, uint? savedId) = await JobsEntry.SaveCompositionAsync(session, CompositionFor(draft, name));
        if (!saved.Succeeded || savedId == null)
            return new SaveResult(false, NameMessage(problem ?? Text(saved)));
        (SessionResult stored, string? refused) = await JobsEntry.SetCompositionFillAsync(session, savedId.Value, ParametersOf(draft));
        if (!stored.Succeeded)
            return new SaveResult(false, refused ?? Text(stored));
        return Ok();
    }

    // Renames a saved composition. The core refuses an empty name and a name another composition of the project uses.
    public async Task<SaveResult> RenameCompositionAsync(int id, string name, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        (SessionResult renamed, string? problem) = await JobsEntry.RenameCompositionAsync(session, (uint)id, name);
        return renamed.Succeeded ? Ok() : new SaveResult(false, NameMessage(problem ?? Text(renamed)));
    }

    // Deletes a saved composition. Its nailing area is kept (spec 011, FR-016).
    public async Task<SaveResult> DeleteCompositionAsync(int id, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        (SessionResult deleted, string? problem) = await JobsEntry.DeleteCompositionAsync(session, (uint)id);
        return deleted.Succeeded ? Ok() : new SaveResult(false, problem ?? Text(deleted));
    }

    // The shape of a stored nailing area, as the page shows it, or null when the nailing area keeps no shape.
    public Prototype.ShapeSpec? ShapeOfNailingArea(int layoutId)
    {
        string? nailingAreaJson = store.ParamsOf((uint)layoutId).NailingAreaJson;
        return nailingAreaJson == null ? null : Prototype.SupportStore.ShapeFromParamsJson(nailingAreaJson, out _);
    }

    // The shape module's name of a nailing area token ("circle" to Circle), or null for a token the page does not draw.
    internal static string? ShapeNameOf(string token) => ShapeNames.GetValueOrDefault(token);

    // The token of a shape module name (Circle to "circle"), or null when no nailing area token has it.
    public static string? TokenOfShape(string shapeName) =>
        ShapeNames.FirstOrDefault(pair => pair.Value == shapeName).Key;

    // The core's duplicate-name refusal, with the text of the page. Any other text passes through.
    private static string NameMessage(string text) =>
        text.Contains(DuplicateNameCode, StringComparison.Ordinal) || text.Contains("already has this name", StringComparison.Ordinal)
            ? DuplicateNameText
            : text;

    // Deletes a nailing area. A nailing area a composition uses is refused with the reason of the core (jobs.nailing_area_in_use), which names the
    // compositions, before the dependents dialog is asked. The dialog lists the results that go with a free nailing area.
    public async Task<SaveResult> DeleteNailingAreaAsync(int layoutId, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        uint layout = (uint)layoutId;
        LayoutInfo? nailingArea = LayoutOf(layoutId);
        if (nailingArea == null)
            return new SaveResult(false, "The nailing area is not in the project.");
        if (JobsEntry.Compositions(session).Any(c => c.Layout == layout))
            return await RefuseUsedNailingAreaAsync(layout);
        SessionResult removed = await store.RemoveAsync(root, nailingArea);
        return removed.Succeeded ? Ok() : new SaveResult(false, Text(removed));
    }

    // The refusal of the removal of a nailing area that compositions use, as loomora_editor_remove_item_report words it. The core
    // refuses the removal and changes nothing, so asking it is the way to read the names of the compositions.
    private async Task<SaveResult> RefuseUsedNailingAreaAsync(uint layout)
    {
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));
        int code = Native.EditorRemoveItemReport(session.EditorHandle, Native.KindLayout, layout, 0, out nint report);
        IReadOnlyList<SessionIssue> issues = ProjectBackend.TakeReport(report);
        if (code == 0)
        {
            session.NotifyEdited(); // the project changed after all: the nailing area is gone
            return Ok();
        }
        SessionIssue? issue = issues.FirstOrDefault(candidate => candidate.IsError);
        return new SaveResult(false, issue == null ? ProjectSession.CodeText(code) : issue.Code + ": " + issue.Message);
    }

    // ---- saved fills (ADR 0044, point 3) ----

    // The request of Compute path for a composition, with the nails of its picture-dependent fill in the `nails` member (spec 011
    // Q5, T013). The fill is run again from the project, so no nails are held from an earlier run. The request is unchanged for
    // a fill that reads no picture. A refused run gives its reason as the refusal.
    public async Task<(string? Request, string? Refusal)> WithRunNailsAsync(string? request, CompositionParams composition,
                                                                            CancellationToken ct)
    {
        ComputeNailsParams? fill = JobsEntry.CompositionFill(session, composition);
        if (request == null || fill == null || !JobsEntry.ReadsPicture(fill))
            return (request, null);
        FillRunResult? run = await RunSavedFillAsync(composition, ct);
        if (run == null || !run.Succeeded)
            return (null, run?.Report ?? "The fill of the composition is not in the project.");
        if (JsonNode.Parse(request) is not JsonObject path)
            return (null, "The Compute path request is not a JSON object.");
        path["nails"] = JobsEntry.NailsArray(run.Nails);
        return (path.ToJsonString(), null);
    }

    // The run of the saved fill of a composition, from the draft the page would save for it. Null when the project holds no fill
    // for the composition. Nothing is stored.
    private async Task<FillRunResult?> RunSavedFillAsync(CompositionParams composition, CancellationToken ct)
    {
        CompositionDraft? draft = SavedDraftOf(composition);
        return draft == null ? null : await RunFillAsync(draft, ct);
    }

    // The draft of a saved composition: the values its fill and its nailing area hold.
    private CompositionDraft? SavedDraftOf(CompositionParams composition)
    {
        ComputeNailsParams? fill = JobsEntry.CompositionFill(session, composition);
        if (composition.Id is not uint id || fill == null)
            return null;
        LayoutParams nailingArea = store.ParamsOf(composition.Layout);
        return new CompositionDraft((int)id, (int)composition.Frame, (int)composition.Layout,
            composition.Image == 0 ? null : (int?)composition.Image, FillOf(fill), fill.DensityMethod, MotifPatternOf(fill.Motif),
            fill.GridSpacingMm, MotifStepOf(fill.Motif), fill.Count, nailingArea.NailDiameterMm, nailingArea.MinDistanceMm,
            composition.Adjustments.Brightness, fill.Seed ?? string.Empty);
    }

    // The pattern of a saved motif object (JobsEntry.MotifObject). Hatching when there is none, as the page default.
    private static string MotifPatternOf(JsonObject? motif) => motif?["pattern"]?.GetValue<string>() ?? "hatching";

    // The step of a saved motif object: the hatching step or the triangulation spacing. 0 when there is no motif.
    private static double MotifStepOf(JsonObject? motif) =>
        motif?["hatching"]?["step_mm"]?.GetValue<double>() ?? motif?["triangulation"]?["spacing_mm"]?.GetValue<double>() ?? 0;

    // ---- availability ----

    // The check of a fill for a picture type by the native fill table (loomora_fill_check, spec 011 section G): whether it is
    // allowed, and the reason when it is not. Throws for a name the table does not know (a caller error).
    private static unsafe (bool Allowed, string Reason) CheckFill(string pictureType, string fill)
    {
        byte[] buffer = new byte[ReasonCapacity];
        int result;
        fixed (byte* reason = buffer)
            result = Native.FillCheck(pictureType, fill, reason, (nuint)buffer.Length);
        return result switch
        {
            1 => (true, string.Empty),
            0 => (false, ReasonText(buffer)),
            _ => throw new ArgumentException($"loomora_fill_check refused the names \"{pictureType}\" and \"{fill}\".", nameof(fill)),
        };
    }

    // The NUL-terminated text the native check wrote to its buffer.
    private static string ReasonText(byte[] buffer)
    {
        int end = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, end < 0 ? buffer.Length : end);
    }

    // Whether a fill reads the picture, so its nails are computed when needed and not stored (ADR 0044, point 3).
    private static bool IsDependent(string fill) => fill is "edge" or "density" or "motif" or "mesh";

    // The UI name of a saved fill: "mesh" with contours, "grid" without.
    private static string FillOf(ComputeNailsParams saved) =>
        saved.Placement == JobsEntry.PlacementMesh ? (saved.Contours ? "mesh" : "grid") : saved.Placement;

    // The picture type saved with the image: "photograph", "solid_shapes", "none" without an image, or null when unreadable.
    private string? PictureTypeOf(int? imageId) =>
        imageId is int image ? JobsEntry.ImageType(session, (uint)image) : "none";

    // ---- run input ----

    // The parameters of the run for a draft (the job's own members are not changed by a run).
    private static ComputeNailsParams ParametersOf(CompositionDraft draft)
    {
        (string placement, bool contours) = PlacementOf(draft.Fill);
        return ComputeNailsParams.Default with
        {
            Frame = (uint)draft.FrameId,
            Layout = (uint)draft.LayoutId,
            Image = draft.ImageId is int image ? (uint?)image : null,
            Placement = placement,
            DensityMethod = draft.DensityMethod,
            GridSpacingMm = draft.GridSpacingMm,
            Contours = contours,
            Count = draft.Count,
            Seed = draft.Seed,
            Motif = placement == JobsEntry.PlacementMotif ? JobsEntry.MotifObject(draft.MotifPattern, draft.MotifStepMm) : null,
        };
    }

    // The placement token and the contours flag of a fill (tasks.md section A).
    private static (string Placement, bool Contours) PlacementOf(string fill) => fill switch
    {
        "grid" => (JobsEntry.PlacementMesh, false),
        "mesh" => (JobsEntry.PlacementMesh, true),
        _ => (fill, false),
    };

    // The request of a run: the parameters, the support and the picture (read only for a dependent fill).
    private async Task<PlacementRequest> RequestAsync(CompositionDraft draft, FrameInfo frame, LayoutParams layout, bool dependent)
    {
        ComputeNailsParams parameters = ParametersOf(draft);
        CompositionPoint offset = OffsetOfNailingArea(draft.LayoutId);
        string json = PlacementBackend.WithOffset(JobsEntry.PlacementJson(parameters, layout, dependent), offset);
        json = WithShape(json, layout.NailingAreaJson);
        PlacementPicture? picture = dependent
            ? await Prototype.ImageEditPipeline.LuminanceAsync(session, CompositionFor(draft, string.Empty))
            : null;
        return GeometryOf(frame, json, picture);
    }

    // Adds the nailing area as its shape parameter to the placement input. The nailing area is sent as its shape, never as a resolved
    // polyline: the placement resolves it, in its own frame.
    private static string WithShape(string json, string? nailingAreaJson)
    {
        if (JsonNode.Parse(json) is not JsonObject root)
            throw new InvalidOperationException("The placement parameters are not a JSON object.");
        if (nailingAreaJson != null)
            root["shape"] = JsonNode.Parse(nailingAreaJson);
        return root.ToJsonString();
    }

    // The offset of a nailing area as the project holds it (ADR 0038: a composition has no offset of its own).
    private CompositionPoint OffsetOfNailingArea(int layoutId)
    {
        (double x, double y) = store.OffsetOf((uint)layoutId);
        return new CompositionPoint(x, y);
    }

    // The box and the outline of the run: the support. The nailing area reaches the core as the shape member of the input (see
    // WithShape), so the run needs no polygon of the nailing area here.
    private static PlacementRequest GeometryOf(FrameInfo frame, string json, PlacementPicture? picture)
    {
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        return new PlacementRequest(json, width, height, frame.Outline, PlacementGeometry.ExclusionsOf(frame.Json), picture);
    }

    // The composition as the picture and the composition entry read it. The name is the given one. The geometry and the
    // adjustments are the draft's (the picture of the page), or the stored ones when the draft has none.
    private CompositionParams CompositionFor(CompositionDraft draft, string name)
    {
        CompositionParams? existing = ExistingComposition(draft.Id);
        CompositionAdjustments adjustments = draft.Adjustments ?? existing?.Adjustments
            ?? new CompositionAdjustments(0, 0, 1, 0, null, false, false, "auto");
        return new CompositionParams(
            draft.Id is int id ? (uint?)id : null,
            name,
            (uint)draft.FrameId,
            (uint)draft.LayoutId,
            (uint)(draft.ImageId ?? 0),
            draft.Geometry ?? existing?.Geometry ?? new CompositionGeometry(0, false, false, 100, new CompositionPoint(0, 0),
                                                                            new CompositionCrop(0, 0, 1, 1)),
            adjustments with { Brightness = draft.Brightness });
    }

    private CompositionParams? ExistingComposition(int? id) =>
        id is int key ? JobsEntry.Compositions(session).FirstOrDefault(c => c.Id == (uint)key) : null;

    // ---- storage ----

    // Moves a nailing area to an offset. The move is refused when the nails of the nailing area would leave the support (CompositionFit).
    private async Task<SaveResult> MoveNailingAreaAsync(uint frame, uint layout, CompositionPoint offset)
    {
        if (RefusedOffset(frame, layout, offset) is SaveResult refusal)
            return refusal;
        (double x, double y) = store.OffsetOf(layout);
        if (x == offset.X && y == offset.Y)
            return Ok();
        SessionResult moved = await store.SetOffset(layout, offset.X, offset.Y);
        return moved.Succeeded ? Ok() : new SaveResult(false, Text(moved));
    }

    // The refusal of an offset that moves the nails of the nailing area off the support, or null when the offset may be set.
    private SaveResult? RefusedOffset(uint frame, uint layout, CompositionPoint candidate)
    {
        (double x, double y) = store.OffsetOf(layout);
        if (x == candidate.X && y == candidate.Y)
            return null;
        CompositionFitAnswer fit = JobsEntry.CheckOffset(session, frame, layout, (x, y), (candidate.X, candidate.Y));
        return fit.Fits ? null : new SaveResult(false, fit.Message);
    }

    // ---- helpers ----

    private IReadOnlyList<LayoutInfo> AllLayouts() => store.Layouts(store.Frames());

    private LayoutInfo? LayoutOf(int id)
    {
        foreach (LayoutInfo layout in AllLayouts())
            if (layout.Id == (uint)id)
                return layout;
        return null;
    }

    private FrameInfo? FrameOf(int id) => store.Frames().Find((uint)id);

    private static string ComputedNameOf(LayoutInfo nailingArea) => nailingArea.Name.Length > 0 ? nailingArea.Name : DefaultComputedName;

    // The shape of a nailing area the store can write: a circle and a square take one size (diameter, side), the other shapes a width
    // and a height. Null for a token the page does not draw (the CSV coordinates).
    internal static Prototype.ShapeSpec? ShapeOf(NailingAreaDraft draft)
    {
        if (!ShapeNames.TryGetValue(draft.Shape, out string? name))
            return null;
        double height = draft.Shape is "circle" or "square" ? draft.WidthMm : draft.HeightMm;
        return new Prototype.ShapeSpec(name, draft.WidthMm, height, new Prototype.ShapeDetails());
    }

    // A copy of the nails of a set, for the caller. The set keeps its nails and is disposed by its owner.
    private static unsafe IReadOnlyList<Native.LoomoraNail> CopyOf(NailSet nails)
    {
        var copy = new Native.LoomoraNail[nails.Count];
        for (int i = 0; i < copy.Length; i++)
            copy[i] = nails.Pointer[i];
        return copy;
    }

    private static string RunRefusal(PlacementRunOutcome outcome)
    {
        if (outcome.Code == Native.ErrCancelled)
            return "Stopped. No nails were created.";
        if (outcome.Field.Length > 0)
            return "No nails were created: the computation refused \"" + outcome.Field + "\".";
        return outcome.Reason.Length > 0 ? outcome.Reason : ProjectSession.CodeText(outcome.Code);
    }

    private static FillRunResult Refused(string reason) =>
        new FillRunResult(false, reason, Array.Empty<Native.LoomoraNail>(), false);

    private static SaveResult Ok() => new SaveResult(true, string.Empty);

    private static string Text(SessionResult result) => (result.Reason + " " + result.Unchanged).Trim();
}
