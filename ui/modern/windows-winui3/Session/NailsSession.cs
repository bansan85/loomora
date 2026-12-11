// The session of the Nails page (ADR 0044, contracts/nails-page.md). The page holds no rule: the availability of a fill,
// its refusals and its storage are decided here and by the core. A zone-only fill (outline, grid) stores its nails in the
// zone. A picture-dependent fill (edge, density, motif, mesh with contours) returns its nails in memory and stores none.
// Fills are named as in tasks.md section A: a grid is the mesh placement without contours.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

// A zone of a support: Id is the layout, UseCount the number of compositions that use it.
internal sealed record ZoneSummary(int Id, string Name, int FrameId, double OffsetXmm, double OffsetYmm, int UseCount);

// A composition of a support. Fill is the UI name of its fill, or empty when it holds none. ImageId is null when the
// composition has no picture. Count is null and Seed empty when it holds no fill. DiameterMm and MinDistanceMm come from its zone.
internal sealed record CompositionSummary(int Id, string Name, int FrameId, int LayoutId, int? ImageId, string Fill, bool Dependent,
                                          int? Count, double DiameterMm, double MinDistanceMm, double Brightness, string Seed);

// One fill for a picture type. Reason is empty when the fill is allowed, else the refusal shown beside it.
internal sealed record FillAvailability(string Fill, bool Allowed, string Reason, bool Dependent);

// The outcome of a run. Report is the text shown to the person (or the refusal). Nails are a copy of the placed nails.
// Stored tells whether the nails were written to the zone.
internal sealed record FillRunResult(bool Succeeded, string Report, IReadOnlyList<Native.LoomoraNail> Nails, bool Stored);

// The outcome of a save. Message is empty on success, else the reason, with the unchanged state when there is one.
internal sealed record SaveResult(bool Succeeded, string Message);

// The values of a zone as the page shows them. Id is null for a new zone. Shape is "rectangle" or "circle". WidthMm is the
// diameter of a circle.
internal sealed record ZoneDraft(int? Id, int FrameId, string Name, string Shape, double WidthMm, double HeightMm,
                                 double OffsetXmm, double OffsetYmm, double MinDistanceMm);

// The values of a composition as the page shows them. Fill is the UI name of section A of tasks.md. The picture type is read
// from the image, not from this draft. DensityMethod follows the names of ComputeNailsParams. MotifPattern and MotifStepMm
// are read for a motif fill only. Seed is 16 lowercase hexadecimal digits, drawn once by the page when the composition is created.
internal sealed record CompositionDraft(int? Id, int FrameId, int LayoutId, int? ImageId, string Fill, string DensityMethod,
                                        string MotifPattern, double GridSpacingMm, double MotifStepMm, int Count,
                                        double DiameterMm, double MinDistanceMm, double Brightness, string Seed);

// The Nails page session. Placement, offset checks and storage go through the existing native calls (the files each method
// uses). The fill table is the native one (loomora_fill_check).
internal sealed class NailsSession
{
    // The UI names of the fills, in the order of the page.
    private static readonly string[] FillNames = { "outline", "grid", "edge", "density", "motif", "mesh" };
    private const string DefaultComputedName = "Computed nails";
    // The size of the buffer the native fill check writes its reason to (NUL-terminated, truncated to this size).
    private const int ReasonCapacity = 256;

    // The last run of a picture-dependent fill, and the nails of each saved composition whose fill was run from the same
    // draft (ADR 0044, point 3). Both are held in memory only, and are read and written on the UI thread only.
    private static (CompositionDraft Draft, IReadOnlyList<Native.LoomoraNail> Nails)? lastRun;
    private static readonly Dictionary<uint, IReadOnlyList<Native.LoomoraNail>> savedRunNails =
        new Dictionary<uint, IReadOnlyList<Native.LoomoraNail>>();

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

    // The zones of a support, in display order. UseCount counts the compositions that name the zone.
    public IReadOnlyList<ZoneSummary> ZonesOf(int frameId)
    {
        IReadOnlyList<CompositionParams> compositions = JobsEntry.Compositions(session);
        var zones = new List<ZoneSummary>();
        foreach (LayoutInfo layout in AllLayouts())
        {
            if ((int)layout.Frame != frameId)
                continue;
            int uses = compositions.Count(c => c.Layout == layout.Id);
            zones.Add(new ZoneSummary((int)layout.Id, layout.Name, (int)layout.Frame, layout.Offset.X, layout.Offset.Y, uses));
        }
        return zones;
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
            LayoutParams zone = store.ParamsOf(composition.Layout);
            string name = fill == null ? string.Empty : FillOf(fill);
            list.Add(new CompositionSummary((int)(composition.Id ?? 0u), composition.Name, (int)composition.Frame,
                                            (int)composition.Layout, composition.Image == 0 ? null : (int?)composition.Image,
                                            name, IsDependent(name), fill?.Count, zone.NailDiameterMm, zone.MinDistanceMm,
                                            composition.Adjustments.Brightness, fill?.Seed ?? string.Empty));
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

    // Computes the nails of the draft with the placement run. A zone-only fill replaces the nails of its zone. A dependent fill
    // returns its nails and stores none: they are the nails of the composition until its fill is saved (KeepRunNails). A
    // refused run returns Succeeded false with the reason in Report.
    public async Task<FillRunResult> RunFillAsync(CompositionDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        string? picture = PictureTypeOf(draft.ImageId);
        if (picture == null)
            return Refused("The picture type of the image cannot be read.");
        (bool allowed, string reason) = CheckFill(picture, draft.Fill);
        if (!allowed)
            return Refused(reason);
        LayoutInfo? zone = LayoutOf(draft.LayoutId);
        FrameInfo? frame = FrameOf(draft.FrameId);
        if (zone == null || frame == null)
            return Refused("The support or the zone is not in the project.");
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
        string report = outcome.Report!.Text(ComputedNameOf(zone));
        IReadOnlyList<Native.LoomoraNail> copy = CopyOf(nails);
        if (dependent)
        {
            lastRun = (draft, copy);
            return new FillRunResult(true, report, copy, false);
        }
        if (nails.Count == 0)
            return new FillRunResult(true, report, copy, false);

        nails.MarkReplaced(zone.NailCount > 0);
        SessionResult saved = await store.SaveAsync(root, new LayoutEdit(zone, zone.Frame, zone.Name, nails,
            runParams.MinDistanceMm, runParams.NailDiameterMm, runParams.MaxNails, runParams.ZoneJson, ClearsMotif: true));
        if (!saved.Succeeded)
            return new FillRunResult(false, Text(saved), copy, false);
        savedRunNails.Clear();
        Prototype.LayoutDrawing.Forget(zone.Id);
        return new FillRunResult(true, report, copy, true);
    }

    // Creates or changes a zone. The nails of the zone are not written here (WritesNails false). The offset is checked
    // against the nails of the zone (CompositionFit) before it is set.
    public async Task<SaveResult> SaveZoneAsync(ZoneDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        Prototype.ShapeSpec? spec = ShapeOf(draft);
        if (spec == null)
            return new SaveResult(false, "The zone shape is not a rectangle or a circle. A file shape changes by its file.");
        LayoutInfo? existing = draft.Id is int id ? LayoutOf(id) : null;
        if (draft.Id != null && existing == null)
            return new SaveResult(false, "The zone is not in the project.");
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
        // The zone moves or changes its distances: the nails held for its compositions no longer follow it.
        savedRunNails.Clear();
        uint layoutId = existing?.Id ?? store.LastAddedId;
        return await MoveZoneAsync((uint)draft.FrameId, layoutId, offset);
    }

    // Saves a composition and its fill: its entry in compositions, then its fill (section H). The nails are not stored here.
    // The nails of the last run are kept for the composition when that run used this draft (KeepRunNails).
    public async Task<SaveResult> SaveCompositionAsync(CompositionDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (draft.Id is int existing)
            savedRunNails.Remove((uint)existing);
        string? picture = PictureTypeOf(draft.ImageId);
        if (picture == null)
            return new SaveResult(false, "The picture type of the image cannot be read.");
        (bool allowed, string reason) = CheckFill(picture, draft.Fill);
        if (!allowed)
            return new SaveResult(false, reason);
        LayoutInfo? zone = LayoutOf(draft.LayoutId);
        if (zone == null)
            return new SaveResult(false, "The zone is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));

        string name = ExistingComposition(draft.Id)?.Name ?? zone.Name + " " + draft.Fill;
        (SessionResult saved, string? problem, uint? savedId) = await JobsEntry.SaveCompositionAsync(session, CompositionFor(draft, name));
        if (!saved.Succeeded || savedId == null)
            return new SaveResult(false, problem ?? Text(saved));
        (SessionResult stored, string? refused) = await JobsEntry.SetCompositionFillAsync(session, savedId.Value, ParametersOf(draft));
        if (!stored.Succeeded)
            return new SaveResult(false, refused ?? Text(stored));
        KeepRunNails(savedId.Value, draft);
        return Ok();
    }

    // Deletes a zone. A zone a composition uses is refused (jobs.zone_in_use). The dependents dialog lists the results that go with it.
    public async Task<SaveResult> DeleteZoneAsync(int layoutId, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        uint layout = (uint)layoutId;
        if (JobsEntry.Compositions(session).Any(c => c.Layout == layout))
            return new SaveResult(false, "jobs.zone_in_use: a composition uses this zone. Delete the composition first.");
        LayoutInfo? zone = LayoutOf(layoutId);
        if (zone == null)
            return new SaveResult(false, "The zone is not in the project.");
        SessionResult removed = await store.RemoveAsync(root, zone);
        return removed.Succeeded ? Ok() : new SaveResult(false, Text(removed));
    }

    // The nails a Compute path request of a saved composition takes for its picture-dependent fill (JobsEntry.WithRunNails).
    // Null when none are held: the fill was not run from its saved draft since the last change of the composition or its zone.
    internal static IReadOnlyList<Native.LoomoraNail>? SavedRunNails(uint composition) =>
        savedRunNails.TryGetValue(composition, out IReadOnlyList<Native.LoomoraNail>? nails) ? nails : null;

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
        CompositionPoint offset = OffsetOfZone(draft.LayoutId);
        string json = PlacementBackend.WithOffset(JobsEntry.PlacementJson(parameters, layout, dependent), offset);
        PlacementPicture? picture = dependent
            ? await Prototype.ImageEditPipeline.LuminanceAsync(session, CompositionFor(draft, string.Empty))
            : null;
        return GeometryOf(frame, parameters.Placement, layout, json, picture, offset);
    }

    // The offset of a zone as the project holds it (ADR 0038: a composition has no offset of its own).
    private CompositionPoint OffsetOfZone(int layoutId)
    {
        (double x, double y) = store.OffsetOf((uint)layoutId);
        return new CompositionPoint(x, y);
    }

    // The box and the outline of the run. An outline run follows the zone, given at its place on the support (plus the offset,
    // the backend moves it back). Other runs use the support, and the backend drops the nails outside the zone.
    private static PlacementRequest GeometryOf(FrameInfo frame, string placement, LayoutParams layout, string json,
                                               PlacementPicture? picture, CompositionPoint offset)
    {
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        double[] outline = frame.Outline;
        IReadOnlyList<double[]> exclusions = PlacementGeometry.ExclusionsOf(frame.Json);
        double[]? zone = placement == JobsEntry.PlacementOutline ? ZonePolygonOf(layout) : null;
        if (zone != null && zone.Length >= 6)
        {
            (width, height) = BoxOfPolygon(zone);
            outline = MovedBy(zone, offset);
            exclusions = Array.Empty<double[]>();
        }
        return new PlacementRequest(json, width, height, outline, exclusions, picture);
    }

    // The polygon of the zone of a layout, or null when the layout has no zone.
    private static double[]? ZonePolygonOf(LayoutParams layout)
    {
        if (layout.ZoneJson == null)
            return null;
        var spec = Prototype.SupportStore.ShapeFromParamsJson(layout.ZoneJson, out double[]? polyline);
        return spec == null ? null : Prototype.SupportStore.Resolve(spec, polyline, out _);
    }

    private static (double Width, double Height) BoxOfPolygon(double[] polygon)
    {
        double minX = double.MaxValue;
        double maxX = double.MinValue;
        double minY = double.MaxValue;
        double maxY = double.MinValue;
        for (int i = 0; i + 1 < polygon.Length; i += 2)
        {
            minX = Math.Min(minX, polygon[i]);
            maxX = Math.Max(maxX, polygon[i]);
            minY = Math.Min(minY, polygon[i + 1]);
            maxY = Math.Max(maxY, polygon[i + 1]);
        }
        return (maxX - minX, maxY - minY);
    }

    // The flat x, y pairs of a polygon moved by an offset (millimetres).
    private static double[] MovedBy(double[] polygon, CompositionPoint offset)
    {
        var moved = new double[polygon.Length];
        for (int i = 0; i + 1 < polygon.Length; i += 2)
        {
            moved[i] = polygon[i] + offset.X;
            moved[i + 1] = polygon[i + 1] + offset.Y;
        }
        return moved;
    }

    // The composition as the picture and the composition entry read it. The geometry and the name of a saved composition are
    // kept. The brightness is the one of the draft.
    private CompositionParams CompositionFor(CompositionDraft draft, string name)
    {
        CompositionParams? existing = ExistingComposition(draft.Id);
        return new CompositionParams(
            draft.Id is int id ? (uint?)id : null,
            existing?.Name ?? name,
            (uint)draft.FrameId,
            (uint)draft.LayoutId,
            (uint)(draft.ImageId ?? 0),
            existing?.Geometry ?? new CompositionGeometry(0, false, false, 100, new CompositionPoint(0, 0),
                                                          new CompositionCrop(0, 0, 1, 1), "rectangular", "subject"),
            (existing?.Adjustments ?? new CompositionAdjustments(0, 0, 1, 0, null, false, false, "auto"))
                with { Brightness = draft.Brightness });
    }

    private CompositionParams? ExistingComposition(int? id) =>
        id is int key ? JobsEntry.Compositions(session).FirstOrDefault(c => c.Id == (uint)key) : null;

    // ---- storage ----

    // Keeps the nails of the last run for a composition just saved, when that run used the same draft. The identifier is not
    // compared: a new composition has none in its run. Any other save drops the nails the composition held.
    private static void KeepRunNails(uint composition, CompositionDraft saved)
    {
        savedRunNails.Remove(composition);
        if (lastRun is { } run && IsDependent(saved.Fill) && (run.Draft with { Id = null }) == (saved with { Id = null }))
            savedRunNails[composition] = run.Nails;
    }

    // Moves a zone to an offset. The move is refused when the nails of the zone would leave the support (CompositionFit).
    private async Task<SaveResult> MoveZoneAsync(uint frame, uint layout, CompositionPoint offset)
    {
        if (RefusedOffset(frame, layout, offset) is SaveResult refusal)
            return refusal;
        (double x, double y) = store.OffsetOf(layout);
        if (x == offset.X && y == offset.Y)
            return Ok();
        SessionResult moved = await store.SetOffset(layout, offset.X, offset.Y);
        return moved.Succeeded ? Ok() : new SaveResult(false, Text(moved));
    }

    // The refusal of an offset that moves the nails of the zone off the support, or null when the offset may be set.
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

    private static string ComputedNameOf(LayoutInfo zone) => zone.Name.Length > 0 ? zone.Name : DefaultComputedName;

    // The shape of a zone the store can write (rectangle or circle), or null for another shape.
    private static Prototype.ShapeSpec? ShapeOf(ZoneDraft draft) => draft.Shape switch
    {
        "rectangle" => new Prototype.ShapeSpec("Rectangle", draft.WidthMm, draft.HeightMm, new Prototype.ShapeDetails()),
        "circle" => new Prototype.ShapeSpec("Circle", draft.WidthMm, draft.WidthMm, new Prototype.ShapeDetails()),
        _ => null,
    };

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
