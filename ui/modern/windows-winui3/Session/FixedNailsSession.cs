// The session of the fixed nail sets of a support (contracts/ui.md section 5, spec 014). A fixed nail set is a layout: a nailing area
// with the nails the Outline or Interior fill computed on its support. The session holds no rule: the placement and the storage go
// through the native calls, and the fill table is the native one (loomora_fill_check).
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

// A fixed nail set of a support: Id is the layout, UsedBy the names of the Strings that use it.
internal sealed record FixedSetSummary(int Id, string Name, int FrameId, double OffsetXmm, double OffsetYmm,
                                       IReadOnlyList<string> UsedBy);

// One fill for an image type. Reason is empty when the fill is allowed, else the refusal shown beside it.
internal sealed record FillAvailability(string Fill, bool Allowed, string Reason, bool Dependent);

// The outcome of a run. Report is the text shown to the person (or the refusal). Nails are a copy of the placed nails. Stored is
// false: a run writes no nails, SaveFixedSetAsync does.
internal sealed record FillRunResult(bool Succeeded, string Report, IReadOnlyList<Native.LoomoraNail> Nails, bool Stored);

// The outcome of a save. Message is empty on success, else the reason, with the unchanged state when there is one.
internal sealed record SaveResult(bool Succeeded, string Message);

// The values of a fixed nail set as the page shows them. Id is null for a new set. Shape is the shape with its sizes and its details,
// as the shape panel holds them (a circle and a square have one size, which is the width and the height). Fill is "outline" or
// "interior" (the names of the core). GridSpacingMm is stored with the set and used by the interior fill only, Count is the number of
// nails asked for.
// Outline is the check box Combine with outline: it is stored with the set, and it adds the outline to the run of the interior fill.
// Method is the interior placement, "delaunay" or "grid" (LayoutStore.MethodDelaunay, MethodGrid): it is read for the interior fill only.
internal sealed record FixedSetDraft(int? Id, int FrameId, string Name, Prototype.ShapeSpec Shape, double OffsetXmm, double OffsetYmm,
                                     string Fill, double GridSpacingMm, int Count, double NailDiameterMm, double MinDistanceMm,
                                     bool Outline, string Method);

// The fixed nail sets of a project: the session of the Fixed nails sub-tab of the Support editor.
internal sealed class FixedNailsSession
{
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

    // The core refuses a name another fixed nail set of the project uses. The page shows the text below.
    private const string DuplicateNameText = "The name is already used in the project.";
    private const string DefaultComputedName = "Computed nails";
    // The refusal of a draft whose fill is not Outline or Interior: the placement of the other fills is the String tab's.
    private const string NoFillReason = "Choose a fill: outline or interior.";
    // The size of the buffer the native fill check writes its reason to (NUL-terminated, truncated to this size).
    private const int ReasonCapacity = 256;

    private readonly ProjectSession session;
    private readonly XamlRoot root;
    private readonly LayoutStore store;

    // The dialogs of the changes (dependents) are shown on `root`.
    internal FixedNailsSession(ProjectSession session, XamlRoot root)
    {
        this.session = session;
        this.root = root;
        store = new LayoutStore(session);
    }

    // ---- reading ----

    // The fixed nail sets of a support, in display order. UsedBy names the Strings whose fixed nail set is the set.
    public IReadOnlyList<FixedSetSummary> FixedSetsOf(int frameId)
    {
        IReadOnlyList<StringParams> strings = JobsEntry.Strings(session);
        var sets = new List<FixedSetSummary>();
        foreach (LayoutInfo layout in AllLayouts())
        {
            if ((int)layout.Frame != frameId)
                continue;
            string[] usedBy = strings.Where(s => s.Layout == layout.Id).Select(s => s.Name).ToArray();
            sets.Add(new FixedSetSummary((int)layout.Id, layout.Name, (int)layout.Frame, layout.Offset.X, layout.Offset.Y, usedBy));
        }
        return sets;
    }

    // ---- changes ----

    // Computes the nails of a fixed nail set with the Outline or Interior fill. The nails are returned and written by SaveFixedSetAsync.
    // A refused run returns Succeeded false with the reason in Report.
    public async Task<FillRunResult> RunFixedFillAsync(FixedSetDraft draft, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (draft.Fill is not ("outline" or "interior"))
            return Refused(NoFillReason);
        (bool allowed, string reason) = CheckFill("none", draft.Fill);
        if (!allowed)
            return Refused(reason);
        FrameInfo? frame = FrameOf(draft.FrameId);
        if (frame == null)
            return Refused("The support is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return Refused(Text(ensured));

        PlacementRequest request = RequestOf(draft, frame);
        PlacementAnswer check = PlacementBackend.Validate(session.EditorHandle, request);
        if (!check.Passed)
            return Refused(check.Message);
        PlacementRunOutcome outcome = await session.RunPlacementAsync(request, null, ct);
        if (!outcome.Succeeded)
            return Refused(RunRefusal(outcome));

        using NailSet nails = outcome.Nails!;
        string report = outcome.Report!.Text(ComputedNameOf(draft.Name));
        return new FillRunResult(true, report, CopyOf(nails), false);
    }

    // Creates or changes a fixed nail set and stores its nails. The nails are those of the run: they replace the nails the set holds,
    // and an empty list clears them. The offset is checked against the support (CompositionFit) before it is set. The core refusal
    // jobs.fixed_nails_blocked comes back as its message.
    public async Task<SaveResult> SaveFixedSetAsync(FixedSetDraft draft, IReadOnlyList<Native.LoomoraNail> nails, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        LayoutInfo? existing = draft.Id is int id ? LayoutOf(id) : null;
        if (draft.Id != null && existing == null)
            return new SaveResult(false, "The fixed nail set is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));
        var offset = (draft.OffsetXmm, draft.OffsetYmm);
        if (existing != null && RefusedOffset((uint)draft.FrameId, existing.Id, offset) is SaveResult refusal)
            return refusal;

        LayoutParams current = await store.ParamsOfAsync(existing?.Id ?? 0u);
        using NailSet layoutNails = NailSet.FromNails(nails);
        layoutNails.MarkReplaced(existing is { NailCount: > 0 });
        SessionResult saved = await store.SaveAsync(root, EditOf(draft, existing, layoutNails, current));
        if (!saved.Succeeded)
            return new SaveResult(false, NameMessage(Text(saved)));
        if (existing != null)
            Prototype.LayoutDrawing.Forget(existing.Id);
        uint layoutId = existing?.Id ?? store.LastAddedId;
        return await MoveFixedSetAsync((uint)draft.FrameId, layoutId, offset);
    }

    // Renames a fixed nail set. The core refuses an empty name and a name another fixed nail set of the project uses.
    public async Task<SaveResult> RenameFixedSetAsync(int id, string name, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        LayoutInfo? existing = LayoutOf(id);
        if (existing == null)
            return new SaveResult(false, "The fixed nail set is not in the project.");
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new SaveResult(false, Text(ensured));
        LayoutParams current = await store.ParamsOfAsync(existing.Id);
        using NailSet none = NailSet.Empty();
        SessionResult renamed = await store.SaveAsync(root, new LayoutEdit(existing, existing.Frame, name, none,
            current.MinDistanceMm, current.NailDiameterMm, current.MaxNails, current.NailingAreaJson, WritesNails: false,
            Outline: current.Outline));
        return renamed.Succeeded ? Ok() : new SaveResult(false, NameMessage(Text(renamed)));
    }

    // Deletes a fixed nail set. The dependents dialog lists the Strings and the results that go with it, and asks first.
    public async Task<SaveResult> DeleteFixedSetAsync(int id, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        LayoutInfo? existing = LayoutOf(id);
        if (existing == null)
            return new SaveResult(false, "The fixed nail set is not in the project.");
        SessionResult removed = await store.RemoveAsync(root, existing);
        return removed.Succeeded ? Ok() : new SaveResult(false, Text(removed));
    }

    // The shape of a stored fixed nail set, as the page shows it, or null when the set keeps no shape.
    public Prototype.ShapeSpec? ShapeOfFixedSet(int id)
    {
        string? nailingAreaJson = store.ParamsOf((uint)id).NailingAreaJson;
        return nailingAreaJson == null ? null : Prototype.SupportStore.ShapeFromParamsJson(nailingAreaJson, out _);
    }

    // The options of a stored fixed nail set: its fill, its nail diameter, its minimum distance (mm), its maximum number of nails (0: no
    // maximum), whether it combines the outline, its interior placement and its grid spacing (mm). Each takes its default when its
    // entry has no such member (outline, 0, false, grid and 10 mm).
    public LayoutParams OptionsOfFixedSet(int id) => store.ParamsOf((uint)id);

    // The shape module's name of a nailing area token ("circle" to Circle), or null for a token the page does not draw.
    internal static string? ShapeNameOf(string token) => ShapeNames.GetValueOrDefault(token);

    // The token of a shape module name (Circle to "circle"), or null when no nailing area token has it.
    public static string? TokenOfShape(string shapeName) =>
        ShapeNames.FirstOrDefault(pair => pair.Value == shapeName).Key;

    // The core's duplicate-name refusal, with the text of the page. Any other text passes through.
    internal static string NameMessage(string text) =>
        text.Contains("already has this name", StringComparison.Ordinal) ? DuplicateNameText : text;

    // ---- run input ----

    // The mesh method and the outline flag of a run. The Interior fill runs the Delaunay mesh for the Delaunay placement and the adaptive
    // grid for the grid, and each takes the outline flag as the check box gives it. The Outline fill runs the adaptive grid with no flag.
    internal static (string MeshMethod, bool Outline) RunMeshOf(string fill, string method, bool outline) =>
        fill != "interior" ? ("adaptive_grid", false)
        : method == LayoutStore.MethodDelaunay ? ("delaunay_triangulation", outline)
        : ("adaptive_grid", outline);

    // The parameters of a run for a draft: the fill with its grid spacing and count, the mesh of RunMeshOf, and no image.
    internal static ComputeNailsParams ParametersOf(FixedSetDraft draft)
    {
        (string meshMethod, bool outline) = RunMeshOf(draft.Fill, draft.Method, draft.Outline);
        return ComputeNailsParams.Default with
        {
            Frame = (uint)draft.FrameId,
            Layout = (uint)(draft.Id ?? 0),
            Placement = draft.Fill == "interior" ? JobsEntry.PlacementMesh : JobsEntry.PlacementOutline,
            MeshMethod = meshMethod,
            Outline = outline,
            Contours = false,
            GridSpacingMm = draft.GridSpacingMm,
            Count = draft.Count,
            Seed = JobsEntry.NewSeed(),
        };
    }

    // The request of a run: the parameters with the nailing area as its shape (the placement resolves it in its own frame), the
    // offset of the set shown (the set may not be stored yet, so the core cannot read it), and the box, the outline and the
    // exclusions of the support.
    private static PlacementRequest RequestOf(FixedSetDraft draft, FrameInfo frame)
    {
        var layout = new LayoutParams(draft.MinDistanceMm, draft.NailDiameterMm, Stored: true,
                                      NailingAreaJson: Prototype.SupportStore.ShapeJson(draft.Shape, null));
        string json = JobsEntry.PlacementJson(ParametersOf(draft), layout, false, (draft.OffsetXmm, draft.OffsetYmm));
        (double width, double height) = PlacementGeometry.BoxOf(frame);
        return new PlacementRequest(json, width, height, frame.Outline, PlacementGeometry.ExclusionsOf(frame.Json));
    }

    // ---- storage ----

    // The edit that stores a fixed nail set with `nails`, which it does not change: the caller marks them as replaced.
    internal static LayoutEdit EditOf(FixedSetDraft draft, LayoutInfo? existing, NailSet nails, LayoutParams current)
    {
        // The placement is stored for the interior fill only: an Outline set keeps the member its entry holds.
        string? method = draft.Fill == "interior" ? draft.Method : null;
        // The grid spacing is stored whatever the fill. An empty box (NaN) keeps the member its entry holds.
        double? gridSpacing = double.IsFinite(draft.GridSpacingMm) ? draft.GridSpacingMm : null;
        return new LayoutEdit(existing, (uint)draft.FrameId, draft.Name, nails, draft.MinDistanceMm, draft.NailDiameterMm,
            current.MaxNails, Prototype.SupportStore.ShapeJson(draft.Shape, null), Outline: draft.Outline, Method: method,
            Fill: draft.Fill, GridSpacingMm: gridSpacing);
    }

    // Moves a fixed nail set to an offset. The move is refused when the nails of the set would leave the support (CompositionFit).
    private async Task<SaveResult> MoveFixedSetAsync(uint frame, uint layout, (double X, double Y) offset)
    {
        if (RefusedOffset(frame, layout, offset) is SaveResult refusal)
            return refusal;
        (double x, double y) = store.OffsetOf(layout);
        if (x == offset.X && y == offset.Y)
            return Ok();
        SessionResult moved = await store.SetOffset(layout, offset.X, offset.Y);
        return moved.Succeeded ? Ok() : new SaveResult(false, Text(moved));
    }

    // The refusal of an offset that moves the nails of the set off the support, or null when the offset may be set.
    private SaveResult? RefusedOffset(uint frame, uint layout, (double X, double Y) candidate)
    {
        (double x, double y) = store.OffsetOf(layout);
        if (x == candidate.X && y == candidate.Y)
            return null;
        CompositionFitAnswer fit = JobsEntry.CheckOffset(session, frame, layout, (x, y), candidate);
        return fit.Fits ? null : new SaveResult(false, fit.Message);
    }

    // ---- availability ----

    // The check of a fill for an image type by the native fill table (loomora_fill_check, spec 011 section G): whether it is
    // allowed, and the reason when it is not. Throws for a name the table does not know (a caller error).
    private static unsafe (bool Allowed, string Reason) CheckFill(string imageType, string fill)
    {
        byte[] buffer = new byte[ReasonCapacity];
        int result;
        fixed (byte* reason = buffer)
            result = Native.FillCheck(imageType, fill, reason, (nuint)buffer.Length);
        return result switch
        {
            1 => (true, string.Empty),
            0 => (false, ReasonText(buffer)),
            _ => throw new ArgumentException($"loomora_fill_check refused the names \"{imageType}\" and \"{fill}\".", nameof(fill)),
        };
    }

    // The NUL-terminated text the native check wrote to its buffer.
    private static string ReasonText(byte[] buffer)
    {
        int end = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, end < 0 ? buffer.Length : end);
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

    private static string ComputedNameOf(string name) => name.Length > 0 ? name : DefaultComputedName;

    // A copy of the nails of a set, for the caller. The set keeps its nails and is disposed by its owner.
    internal static unsafe IReadOnlyList<Native.LoomoraNail> CopyOf(NailSet nails)
    {
        var copy = new Native.LoomoraNail[nails.Count];
        for (int i = 0; i < copy.Length; i++)
            copy[i] = nails.Pointer[i];
        return copy;
    }

    internal static string RunRefusal(PlacementRunOutcome outcome)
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
