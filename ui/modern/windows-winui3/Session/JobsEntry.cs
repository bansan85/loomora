// The compute parameters of the project (ADR 0025, amended by ADR 0026 and ADR 0029): the entry compute.json.
// It is read through the session (ProjectSession.ReadEntry: the entry the editor holds, else the one of the saved
// file) and written the one way every page writes it: the whole text is checked and normalised against the items of
// the editor (ProjectSession.CheckJobsAsync, loomora_jobs_validate), then stored (ProjectSession.SetComputeAsync,
// loomora_editor_set_compute), so that the Images, Nail layouts, Spools, Network and Compute pages all start
// from what the others stored. A member this class does not edit is kept as it is. This file handles
// compute_path (the Compute path page and the weaving strategy of the Spools page), compute_nails (the Compute nails
// page) and network.mode (the Network page). It also handles the compositions of spec 007 (compute.json
// compositions, and the composition member of compute_nails and compute_path, which copies the frame, layout
// and image of the composition).
// Source: docs/implementation/adr/0025-compute-parameters-extension-entry.md, 0026-compute-parameters-amendment.md and
// 0028-compute-parameters-stored.md, tasks.md T065, T086, T087; docs/implementation/specs/007-job-composition/data-model.md and
// contracts/compute-json.md.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// The object of the hatching fill pattern of compute_path (ADR 0028, point 2): written only for "hatching".
internal sealed record HatchingParams(double AngleDeg, double StepMm);

// The object of the polygonal_patterns fill pattern of compute_path: written only for "polygonal_patterns".
internal sealed record PolygonalParams(string Shape, double CellSizeMm);

// The object of the least_squares algorithm of compute_path: written only for "least_squares".
internal sealed record LeastSquaresParams(double RegularisationLambda, bool NonNegative);

// The object of the metaheuristic algorithm of compute_path: written only for "metaheuristic".
internal sealed record MetaheuristicParams(string Variant, int Iterations);

// The members of compute_path (ADR 0026, point 1; ADR 0028, points 2 and 3). `nail_count` is not one of them: the
// number of nails is the chosen layout's. StartNail is null for the first nail of the layout chosen on the page. Frame,
// Layout and Image are null when nothing is chosen; Spools is null when every spool is chosen (absent in the file) and
// empty when none is; ResultName is null when the name is empty (absent in the file).
internal sealed record ComputePathParams(
    string Mode, string Algorithm, string FillPattern, double MaxLengthM, double ErrorThresholdPct, uint? StartNail,
    int LineCount, double Transparency, double StringDiameterMm, double Contrast, string Resolution, string Engine,
    string Strategy, uint? Frame, uint? Layout, uint? Image, uint[]? Spools, string? ResultName,
    HatchingParams Hatching, PolygonalParams Polygonal, LeastSquaresParams LeastSquares,
    MetaheuristicParams Metaheuristic, uint Seed, bool CompareStrategies)
{
    // The values of a project that never saved the Compute path page (the defaults of the page, ADR 0028).
    public static ComputePathParams Default { get; } = new ComputePathParams(
        JobsEntry.ModePhoto, JobsEntry.Greedy, JobsEntry.NoFillPattern, 300, 1, null, 3000, 1, 0.3, 0,
        JobsEntry.StandardResolution, JobsEntry.AutoEngine, JobsEntry.Sequential,
        null, null, null, null, null,
        new HatchingParams(45, 5), new PolygonalParams(JobsEntry.SquaresShape, 10),
        new LeastSquaresParams(0.1, false), new MetaheuristicParams(JobsEntry.GeneticVariant, 10000),
        42, false);
}

// A point of a composition: the offset in millimetres (origin at the centre of the support, Y up), or the pan as
// fractions of the picture (data-model.md, compute-json.md).
internal sealed record CompositionPoint(double X, double Y);

// The crop of a composition: left and top from 0 to 1, width and height above 0, as fractions of the picture
// after rotation.
internal sealed record CompositionCrop(double Left, double Top, double Width, double Height);

// The geometry of a composition. Fit is "rectangular" or "circular"; Centring is "subject", "frame" or "manual"
// (the closed lists of the backend, ADR 0025 and spec 007 D3).
internal sealed record CompositionGeometry(
    double Rotation, bool FlipHorizontal, bool FlipVertical, double Zoom, CompositionPoint Pan, CompositionCrop Crop,
    string Fit, string Centring);

// The adjustments of a composition, with the keys and ranges of images.<id>.adjustments (ADR 0025). Threshold is null
// while its step is off. InvertMode is "auto" or "manual".
internal sealed record CompositionAdjustments(
    double Brightness, double Contrast, double Gamma, double Blur, int? Threshold, bool Grayscale, bool Invert,
    string InvertMode);

// A composition of the project (compute.json compositions.<id>, spec 007). Id is null for a composition not saved
// yet: the project gives it the next identifier. Frame, Layout and Image name items of the project.
internal sealed record CompositionParams(
    uint? Id, string Name, uint Frame, uint Layout, uint Image, CompositionPoint Offset, CompositionGeometry Geometry,
    CompositionAdjustments Adjustments)
{
    // The combo items of the pages show the name of a composition (the other items of the pages do too).
    public override string ToString() => Name;
}

// The members of compute_nails: the ids of the support, the nail layout and the image, the placement and the
// parameters of that placement (the other two parameter objects are not stored, ADR 0025 decision 6), the black and
// white threshold of the singular-point placement (spec 008, edge.black_white_threshold), the name of the computed nails
// (ADR 0028, point 1), the number of nails requested and the seed (ADR 0033). The zones are not stored: each placement
// uses the zones of its type (spec 008, FR-012, FR-013).
// Frame, Layout and Image are not read from Default (the page takes the first item when nothing is stored). Image is
// null when the project has no picture: only the outline placement is saved then (ADR 0033, point 2), and the member
// is absent from the file. BlackWhiteThreshold is null when the file holds none: the page then computes the automatic
// threshold of the picture. Seed is null while no seed is held: the page draws it once (JobsEntry.NewSeed).
internal sealed record ComputeNailsParams(
    uint Frame, uint Layout, uint? Image, string Placement, string Detector, int LowThreshold, int HighThreshold,
    int? BlackWhiteThreshold, string DensityMethod, double DensityPercent, string MeshMethod, double GridSpacingMm, bool Contours,
    string ComputedName, int Count, string? Seed)
{
    // The values of a project that holds no compute_nails object (the defaults of the page, ADR 0028, point 1).
    public static ComputeNailsParams Default { get; } = new ComputeNailsParams(
        0, 0, null, JobsEntry.PlacementOutline, "canny", 50, 150, null, "voronoi_halftoning", 50, "adaptive_grid", 10, true,
        "Computed nails", 200, null);
}

internal static class JobsEntry
{
    // The entry of the project and the closed token lists the pages use.
    internal const string EntryName = "compute.json";
    internal const string Sequential = "sequential";
    internal const string Interleaved = "interleaved";
    // The network mode: "local" is the only one the project accepts (network.mode, ADR 0025).
    internal const string LocalNetwork = "local";

    // compute_path.mode: the drawing mode (ADR 0026 and the owner's decision of 2026-11-24).
    internal const string ModePhoto = "photo";
    internal const string ModeVector = "vector";
    // compute_path.algorithm.
    internal const string Greedy = "greedy";
    internal const string LeastSquares = "least_squares";
    internal const string Metaheuristic = "metaheuristic";
    // compute_path.fill_pattern; "none" is the value for a photograph.
    internal const string NoFillPattern = "none";
    internal const string HatchingPattern = "hatching";
    internal const string PolygonalPattern = "polygonal_patterns";
    // The defaults of compute_path.polygonal_patterns.shape and compute_path.metaheuristic.variant (ADR 0028).
    internal const string SquaresShape = "squares";
    internal const string GeneticVariant = "genetic_algorithm";
    internal const string StandardResolution = "standard";
    internal const string AutoEngine = "auto";
    // compute_nails.placement.
    internal const string PlacementOutline = "outline";
    internal const string PlacementEdge = "edge";
    internal const string PlacementDensity = "density";
    internal const string PlacementMesh = "mesh";

    private const string Unchanged = "The project is unchanged.";

    // One change of the entry at a time: a change reads the entry, awaits the editor and the check, then stores.
    private static readonly SemaphoreSlim Gate = new SemaphoreSlim(1, 1);

    // ---- compute_path ----

    // The parameters of the compute path as the project holds them (the defaults for a member it does not hold or
    // cannot read); Stored tells whether the project holds a compute_path object at all.
    public static (ComputePathParams Params, bool Stored) ComputePath(ProjectSession session)
    {
        if (ReadRoot(session)?["compute_path"] is not JsonObject path)
            return (ComputePathParams.Default, false);
        return (FromObject(path), true);
    }

    // The compute_path object of the project as JSON text: the request of loomora_path_job_create and of
    // loomora_path_validate (data-model "Request"; the members the backend does not read are ignored). Null when the
    // project holds no compute_path object.
    public static string? RequestJson(ProjectSession session) => ReadRoot(session)?["compute_path"]?.ToJsonString();

    // The request of the parameters the page holds, not saved (spec 006 T063): the members Save would write, for
    // loomora_path_validate. The project is not changed.
    public static string RequestFor(ComputePathParams p)
    {
        var path = new JsonObject();
        Fill(path, p);
        return path.ToJsonString();
    }

    // The members of a compute_path object, and the defaults for the members it does not hold. A project saved before
    // ADR 0026 holds the algorithm in `mode`: it is read as the algorithm, with the drawing mode "photo".
    private static ComputePathParams FromObject(JsonObject path)
    {
        ComputePathParams defaults = ComputePathParams.Default;
        string mode = Token(path, "mode") ?? defaults.Mode;
        string? algorithm = Token(path, "algorithm");
        if (algorithm == null && (mode == Greedy || mode == LeastSquares || mode == Metaheuristic))
        {
            algorithm = mode;
            mode = ModePhoto;
        }
        uint? start = path["start_nail"] is JsonValue value && value.TryGetValue(out uint nail) ? nail : null;
        JsonObject hatching = Child(path, "hatching");
        JsonObject polygonal = Child(path, "polygonal_patterns");
        JsonObject leastSquares = Child(path, "least_squares");
        JsonObject metaheuristic = Child(path, "metaheuristic");
        return new ComputePathParams(
            mode, algorithm ?? defaults.Algorithm, Token(path, "fill_pattern") ?? defaults.FillPattern,
            Number(path, "max_length_m") ?? defaults.MaxLengthM,
            Number(path, "error_threshold_pct") ?? defaults.ErrorThresholdPct, start,
            (int?)Number(path, "line_count") ?? defaults.LineCount, Number(path, "transparency") ?? defaults.Transparency,
            Number(path, "string_diameter_mm") ?? defaults.StringDiameterMm, Number(path, "contrast") ?? defaults.Contrast,
            Token(path, "resolution") ?? defaults.Resolution, Token(path, "engine") ?? defaults.Engine,
            Token(path, "strategy") ?? defaults.Strategy,
            Id(path, "frame"), Id(path, "layout"), Id(path, "image"), Ids(path["spools"]), Token(path, "result_name"),
            new HatchingParams(Number(hatching, "angle_deg") ?? defaults.Hatching.AngleDeg,
                               Number(hatching, "step_mm") ?? defaults.Hatching.StepMm),
            new PolygonalParams(Token(polygonal, "shape") ?? defaults.Polygonal.Shape,
                                Number(polygonal, "cell_size_mm") ?? defaults.Polygonal.CellSizeMm),
            new LeastSquaresParams(
                Number(leastSquares, "regularisation_lambda") ?? defaults.LeastSquares.RegularisationLambda,
                Flag(leastSquares, "non_negative") ?? defaults.LeastSquares.NonNegative),
            new MetaheuristicParams(Token(metaheuristic, "variant") ?? defaults.Metaheuristic.Variant,
                                    (int?)Number(metaheuristic, "iterations") ?? defaults.Metaheuristic.Iterations),
            Id(path, "seed") ?? defaults.Seed, Flag(path, "compare_strategies") ?? defaults.CompareStrategies);
    }

    // Saves every member of compute_path from `parameters`; the members of the object this class does not know are kept.
    public static Task<(SessionResult Result, string? Problem)> SetComputePathAsync(ProjectSession session,
                                                                                     ComputePathParams parameters) =>
        UpdateAsync(session, root =>
        {
            JsonObject path = root["compute_path"] as JsonObject ?? new JsonObject();
            Fill(path, parameters);
            root["compute_path"] = path;
        });

    // The weaving strategy of the project: "sequential" or "interleaved" ("sequential" when none is saved).
    public static string Strategy(ProjectSession session) => ComputePath(session).Params.Strategy == Interleaved
        ? Interleaved : Sequential;

    // Saves the weaving strategy (one of the two tokens above) in compute_path.strategy, completing the object with
    // the defaults for the members the person did not choose. `problem` is the reason of a refusal by the validation
    // (the field and why), which is more exact than the status code, or null.
    public static Task<(SessionResult Result, string? Problem)> SetStrategyAsync(ProjectSession session,
                                                                                  string strategy) =>
        UpdateAsync(session, root =>
        {
            // The whole object is written from the members it holds and the defaults of the others, so that the
            // strategy is saved with every member the check requires (ADR 0028, point 4).
            JsonObject path = root["compute_path"] as JsonObject ?? new JsonObject();
            Fill(path, FromObject(path) with { Strategy = strategy });
            root["version"] = 1;
            root["compute_path"] = path;
        });

    // ---- compute_nails ----

    // The parameters of the nails computation as the project holds them, or null when it holds none (or one that
    // cannot be read). The members of the objects of the placements other than the stored one are the defaults.
    public static ComputeNailsParams? ComputeNails(ProjectSession session)
    {
        if (ReadRoot(session)?["compute_nails"] is not JsonObject nails)
            return null;
        if (Id(nails, "frame") is not uint frame || Id(nails, "layout") is not uint layout ||
            Token(nails, "placement") is not string placement)
            return null;
        JsonObject edge = nails["edge"] as JsonObject ?? new JsonObject();
        JsonObject density = nails["density"] as JsonObject ?? new JsonObject();
        JsonObject mesh = nails["mesh"] as JsonObject ?? new JsonObject();
        // A file that still holds the former `targets` member opens: the member is ignored and not written back (FillNails).
        ComputeNailsParams defaults = ComputeNailsParams.Default;
        return new ComputeNailsParams(frame, layout, Id(nails, "image"), placement,
            Token(edge, "detector") ?? "canny", (int?)Number(edge, "low_threshold") ?? 50,
            (int?)Number(edge, "high_threshold") ?? 150, (int?)Number(edge, "black_white_threshold"),
            Token(density, "method") ?? defaults.DensityMethod, Number(density, "percent") ?? 50,
            Token(mesh, "method") ?? "adaptive_grid", Number(mesh, "grid_spacing_mm") ?? 10,
            Flag(mesh, "contours") ?? defaults.Contours,
            Token(nails, "computed_name") ?? defaults.ComputedName, (int?)Number(nails, "count") ?? defaults.Count,
            Token(nails, "seed"));
    }

    // Saves compute_nails (FillNails): the one parameter object the placement needs is kept and the others are removed,
    // so that what is stored is what is used. The members this class does not know are kept.
    public static Task<(SessionResult Result, string? Problem)> SetComputeNailsAsync(ProjectSession session,
                                                                                       ComputeNailsParams parameters) =>
        UpdateAsync(session, root =>
        {
            JsonObject nails = root["compute_nails"] as JsonObject ?? new JsonObject();
            FillNails(nails, parameters);
            root["version"] = 1;
            root["compute_nails"] = nails;
        });

    // The parameters of the placement check as JSON (contracts/c-api-placement.md, Check): the members of compute_nails,
    // the image left out when there is no picture, and the minimum distance and the nail diameter of the chosen layout
    // (data-model.md, sections 1 and 2).
    internal static string PlacementJson(ComputeNailsParams parameters, LayoutParams layout, bool hasPicture)
    {
        var json = new JsonObject();
        FillNails(json, parameters);
        if (!hasPicture)
            json.Remove("image");
        json["min_distance_mm"] = layout.MinDistanceMm;
        json["nail_diameter_mm"] = layout.NailDiameterMm;
        // The limits of the layout: the backend refuses a count above the maximum and drops the nails outside the zone.
        if (layout.MaxNails > 0)
            json["max_nails"] = layout.MaxNails;
        if (layout.ZoneJson != null && JsonNode.Parse(layout.ZoneJson) is JsonObject zone)
            json["shape"] = zone;
        return json.ToJsonString();
    }

    // A new seed: 8 of the system random bytes, as 16 lowercase hex digits (research R12).
    internal static string NewSeed() => Convert.ToHexString(RandomBytes.Get16(), 0, 8).ToLowerInvariant();

    // Sets the members of compute_nails from `parameters`, with the placement object of the chosen placement only. A seed
    // already stored is kept: it is drawn once and never changes (ADR 0033).
    private static void FillNails(JsonObject nails, ComputeNailsParams parameters)
    {
        nails["frame"] = parameters.Frame;
        nails["layout"] = parameters.Layout;
        SetOrRemove(nails, "image", parameters.Image.HasValue ? JsonValue.Create(parameters.Image.Value) : null);
        nails["placement"] = parameters.Placement;
        // The zones are not stored (spec 008, FR-013): the former `targets` member is removed, never written.
        nails.Remove("targets");
        nails["computed_name"] = parameters.ComputedName;
        nails["count"] = parameters.Count;
        nails["seed"] = Token(nails, "seed") ?? parameters.Seed ?? NewSeed();
        nails.Remove("edge");
        nails.Remove("density");
        nails.Remove("mesh");
        switch (parameters.Placement)
        {
            case PlacementEdge:
                {
                    var edge = new JsonObject
                    {
                        ["detector"] = parameters.Detector,
                        ["low_threshold"] = parameters.LowThreshold,
                        ["high_threshold"] = parameters.HighThreshold,
                    };
                    if (parameters.BlackWhiteThreshold is int blackWhite)
                        edge["black_white_threshold"] = blackWhite;
                    nails["edge"] = edge;
                }
                break;
            case PlacementDensity:
                nails["density"] = new JsonObject
                {
                    ["method"] = parameters.DensityMethod,
                    ["percent"] = parameters.DensityPercent,
                };
                break;
            case PlacementMesh:
                nails["mesh"] = new JsonObject
                {
                    ["method"] = parameters.MeshMethod,
                    ["grid_spacing_mm"] = parameters.GridSpacingMm,
                    ["contours"] = parameters.Contours,
                };
                break;
        }
    }

    // ---- images ----

    // The picture type saved for an image (images.<id>.adjustments.type: "solid_shapes" or "photograph"), or null.
    public static string? ImageType(ProjectSession session, uint image)
    {
        if (ReadRoot(session)?["images"] is JsonObject images &&
            images[image.ToString(CultureInfo.InvariantCulture)] is JsonObject entry &&
            entry["adjustments"] is JsonObject adjustments)
            return Token(adjustments, "type");
        return null;
    }

    // ---- network ----

    // The network mode of the project ("local", the only one accepted), or null when the entry does not hold one yet.
    public static string? NetworkMode(ProjectSession session) =>
        ReadRoot(session)?["network"] is JsonObject network ? Token(network, "mode") : null;

    // Saves the network mode in network.mode (only "local" is accepted, ADR 0025); the other members of network are
    // kept. The same steps as SetStrategyAsync.
    public static Task<(SessionResult Result, string? Problem)> SetNetworkModeAsync(ProjectSession session, string mode) =>
        UpdateAsync(session, root =>
        {
            root["version"] = 1;
            if (root["network"] is JsonObject network)
                network["mode"] = mode;
            else
                root["network"] = new JsonObject { ["mode"] = mode };
        });

    // ---- compositions (spec 007) ----

    // The compositions of the project, in the order of the file. An entry that cannot be read is left out.
    public static IReadOnlyList<CompositionParams> Compositions(ProjectSession session)
    {
        var list = new List<CompositionParams>();
        if (ReadRoot(session)?["compositions"] is not JsonObject compositions)
            return list;
        foreach (KeyValuePair<string, JsonNode?> entry in compositions)
        {
            if (uint.TryParse(entry.Key, NumberStyles.None, CultureInfo.InvariantCulture, out uint id) &&
                entry.Value is JsonObject composition && ReadComposition(composition, id) is CompositionParams read)
                list.Add(read);
        }
        return list;
    }

    // Saves a composition (T017): compositions.<id> takes the members of `composition` (the members this class
    // does not know are kept). A new composition takes next_composition_id, which then moves past it and never
    // decreases. The whole text is checked by the backend (refusals, such as a duplicate name, pass through with
    // their field). Returns the identifier saved, or null when nothing was saved. Images are never written here
    // (T041).
    public static async Task<(SessionResult Result, string? Problem, uint? Id)> SaveCompositionAsync(
        ProjectSession session, CompositionParams composition)
    {
        ulong next = Unsigned(ReadRoot(session) ?? new JsonObject(), "next_composition_id") ?? 1;
        if (composition.Id == null && next > uint.MaxValue)
        {
            string exhausted = "next_composition_id: no composition identifier is left.";
            return (SessionResult.Fail(Native.ErrInvalidItem, exhausted, Unchanged), exhausted, null);
        }
        uint id = composition.Id ?? (uint)next;
        (SessionResult result, string? problem) = await UpdateAsync(session, root =>
        {
            if (root["compositions"] is not JsonObject compositions)
            {
                compositions = new JsonObject();
                root["compositions"] = compositions;
            }
            string key = id.ToString(CultureInfo.InvariantCulture);
            if (compositions[key] is not JsonObject entry)
            {
                entry = new JsonObject();
                compositions[key] = entry;
            }
            FillComposition(entry, composition);
            ulong after = Unsigned(root, "next_composition_id") ?? 1;
            root["next_composition_id"] = JsonValue.Create(Math.Max(after, (ulong)id + 1));
        });
        // The recent list shows the thumbnail of the project: it is brought up to date with the composition saved.
        if (result.Succeeded)
            session.RefreshRecentThumbnail();
        return (result, problem, result.Succeeded ? (uint?)id : null);
    }

    // The composition of compute_nails (T048) or of compute_path (T056), or null when the job names none.
    public static uint? ComputeNailsComposition(ProjectSession session) => JobComposition(session, "compute_nails");

    public static uint? ComputePathComposition(ProjectSession session) => JobComposition(session, "compute_path");

    // Sets (or, with null, removes) compute_nails.composition. The frame, layout and image of the job are then
    // those of the composition (DeriveFromComposition, in the write). A compute_nails object that does not exist
    // is created only when a composition is set, and the backend then refuses it for the members it lacks.
    public static Task<(SessionResult Result, string? Problem)> SetComputeNailsCompositionAsync(ProjectSession session,
                                                                                               uint? composition) =>
        UpdateAsync(session, root =>
        {
            if (root["compute_nails"] is not JsonObject nails)
            {
                if (composition == null)
                    return;
                nails = new JsonObject();
                root["compute_nails"] = nails;
            }
            SetOrRemove(nails, "composition", composition is uint id ? JsonValue.Create(id) : null);
        });

    // Sets (or, with null, removes) compute_path.composition, as SetStrategyAsync does: the object is completed
    // with the defaults of the members it does not hold, then the frame, layout and image follow the composition
    // (T056).
    public static Task<(SessionResult Result, string? Problem)> SetComputePathCompositionAsync(ProjectSession session,
                                                                                             uint? composition) =>
        UpdateAsync(session, root =>
        {
            if (root["compute_path"] is not JsonObject path)
            {
                if (composition == null)
                    return;
                path = new JsonObject();
                root["compute_path"] = path;
            }
            Fill(path, FromObject(path));
            SetOrRemove(path, "composition", composition is uint id ? JsonValue.Create(id) : null);
        });

    // The containment of a layout of `frame` on its support, shifted by the offset in millimetres
    // (loomora_composition_fit_check, spec 007 D6): the backend's answer, nothing is stored. The editor is
    // created first when needed; the answer names the refused member (offset, frame or layout) with its message.
    public static async Task<CompositionFitAnswer> CheckFitAsync(ProjectSession session, uint frame, uint layout,
                                                                 double offsetXMm, double offsetYMm)
    {
        SessionResult ensured = await session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            return new CompositionFitAnswer(false, string.Empty, ensured.Reason);
        return CompositionFitBackend.Check(session.EditorHandle, frame, layout, offsetXMm, offsetYMm);
    }

    // The reason a composition cannot be deleted, shown by the page and enforced by DeleteCompositionAsync: a job
    // names it (compute_nails or compute_path). The results check comes with the Compute pages (spec 007, iteration 6).
    public const string InJobReason = "Remove this composition from its job first.";

    public static string? InJobReasonFor(ProjectSession session, uint id) =>
        ComputeNailsComposition(session) == id || ComputePathComposition(session) == id ? InJobReason : null;

    // The results that name a composition (FR-031): a result computed from it carries the snapshot of the composition, its
    // "composition" member with the id (core/src/path/job.cpp). Read from the editor's items, so the staged results count too.
    public static IReadOnlyList<ResultRecord> ResultsOfComposition(ProjectSession session, uint id)
    {
        var named = new List<ResultRecord>();
        foreach (ResultRecord result in ResultItems.Read(session))
            if (result.Raw["composition"] is JsonObject snapshot && Id(snapshot, "id") == id)
                named.Add(result);
        return named;
    }

    // Renames a composition (FR-020): compositions.<id>.name takes `name`. The backend refuses an empty name and a
    // name another composition already has; its message passes through as the problem.
    public static async Task<(SessionResult Result, string? Problem)> RenameCompositionAsync(ProjectSession session,
                                                                                             uint id, string name)
    {
        string key = id.ToString(CultureInfo.InvariantCulture);
        bool found = false;
        (SessionResult result, string? problem) = await UpdateAsync(session, root =>
        {
            if (root["compositions"] is JsonObject compositions && compositions[key] is JsonObject entry)
            {
                entry["name"] = name;
                found = true;
            }
        });
        if (!found && result.Succeeded)
        {
            string missing = "This composition is not in the project.";
            return (SessionResult.Fail(Native.ErrNotFound, missing, Unchanged), missing);
        }
        return (result, problem);
    }

    // Deletes a composition without results (FR-020): compositions.<id> is removed; next_composition_id keeps its
    // value, so the identifier is never reused. A composition a job names is refused (InJobReason).
    public static async Task<(SessionResult Result, string? Problem)> DeleteCompositionAsync(ProjectSession session,
                                                                                            uint id)
    {
        string? reason = InJobReasonFor(session, id);
        if (reason != null)
            return (SessionResult.Fail(Native.ErrInvalidItem, reason, Unchanged), reason);
        string key = id.ToString(CultureInfo.InvariantCulture);
        return await UpdateAsync(session, root =>
        {
            if (root["compositions"] is JsonObject compositions)
                compositions.Remove(key);
        });
    }

    // ---- internals ----

    // Reads the entry, lets `change` edit it, checks and normalises the result against the items of the editor, and
    // stores it. Nothing is stored when the normalised text equals the current one (the project stays as it is), when
    // the entry cannot be read (it is never overwritten) or when the check refuses it (the reason names the field).
    private static async Task<(SessionResult Result, string? Problem)> UpdateAsync(ProjectSession session,
                                                                                   Action<JsonObject> change)
    {
        await Gate.WaitAsync();
        try
        {
            SessionResult ensured = await session.EnsureEditorAsync();
            if (!ensured.Succeeded)
                return (ensured, null);
            JsonObject root;
            string? current = Text(session);
            try
            {
                root = current == null ? new JsonObject { ["version"] = 1 } : JsonNode.Parse(current) as JsonObject
                    ?? throw new JsonException();
            }
            catch (JsonException)
            {
                string unreadable = "The saved parameters of the project (" + EntryName + ") cannot be read.";
                return (SessionResult.Fail(Native.ErrInvalidItem, unreadable, Unchanged), unreadable);
            }
            change(root);
            DeriveFromComposition(root, "compute_nails");
            DeriveFromComposition(root, "compute_path");
            JobsCheck check = await session.CheckJobsAsync(root.ToJsonString());
            if (!check.Succeeded || check.Normalised == null)
                return (SessionResult.Fail(Native.ErrInvalidItem, check.Message, Unchanged), check.Message);
            if (current != null && Encoding.UTF8.GetString(check.Normalised) == current)
                return (SessionResult.Ok(), null);
            return (await session.SetComputeAsync(check.Normalised), null);
        }
        finally
        {
            Gate.Release();
        }
    }

    // The text of the entry as the project holds it now, or null when there is none.
    private static string? Text(ProjectSession session)
    {
        byte[]? bytes = session.ReadEntry(EntryName);
        return bytes == null ? null : Encoding.UTF8.GetString(bytes);
    }

    // The entry as an object, or null when there is none or it cannot be read (a page then shows the defaults).
    private static JsonObject? ReadRoot(ProjectSession session)
    {
        if (!session.HasProject)
            return null;
        try
        {
            string? text = Text(session);
            return text == null ? null : JsonNode.Parse(text) as JsonObject;
        }
        catch (JsonException)
        {
            return null;
        }
    }

    // Sets every member of compute_path from `p`. The members that are not chosen are removed: the frame, layout,
    // image, spools and result name when there is none, and the object of each fill pattern or algorithm that is not
    // the chosen one, so that what is stored is what is used (ADR 0028, points 2 and 3). The members this class does
    // not know are kept.
    private static void Fill(JsonObject path, ComputePathParams p)
    {
        path["mode"] = p.Mode;
        path["algorithm"] = p.Algorithm;
        path["fill_pattern"] = p.FillPattern;
        path["max_length_m"] = p.MaxLengthM;
        path["error_threshold_pct"] = p.ErrorThresholdPct;
        path["start_nail"] = p.StartNail.HasValue ? JsonValue.Create(p.StartNail.Value) : null;
        path["line_count"] = p.LineCount;
        path["transparency"] = p.Transparency;
        path["string_diameter_mm"] = p.StringDiameterMm;
        path["contrast"] = p.Contrast;
        path["resolution"] = p.Resolution;
        path["engine"] = p.Engine;
        path["strategy"] = p.Strategy;
        path["seed"] = p.Seed;
        path["compare_strategies"] = p.CompareStrategies;
        SetOrRemove(path, "frame", p.Frame.HasValue ? JsonValue.Create(p.Frame.Value) : null);
        SetOrRemove(path, "layout", p.Layout.HasValue ? JsonValue.Create(p.Layout.Value) : null);
        SetOrRemove(path, "image", p.Image.HasValue ? JsonValue.Create(p.Image.Value) : null);
        SetOrRemove(path, "spools", p.Spools == null ? null : IdArray(p.Spools));
        SetOrRemove(path, "result_name", string.IsNullOrEmpty(p.ResultName) ? null : JsonValue.Create(p.ResultName));
        SetOrRemove(path, HatchingPattern, p.FillPattern != HatchingPattern ? null : new JsonObject
        {
            ["angle_deg"] = p.Hatching.AngleDeg,
            ["step_mm"] = p.Hatching.StepMm,
        });
        SetOrRemove(path, PolygonalPattern, p.FillPattern != PolygonalPattern ? null : new JsonObject
        {
            ["shape"] = p.Polygonal.Shape,
            ["cell_size_mm"] = p.Polygonal.CellSizeMm,
        });
        SetOrRemove(path, LeastSquares, p.Algorithm != LeastSquares ? null : new JsonObject
        {
            ["regularisation_lambda"] = p.LeastSquares.RegularisationLambda,
            ["non_negative"] = p.LeastSquares.NonNegative,
        });
        SetOrRemove(path, Metaheuristic, p.Algorithm != Metaheuristic ? null : new JsonObject
        {
            ["variant"] = p.Metaheuristic.Variant,
            ["iterations"] = p.Metaheuristic.Iterations,
        });
    }

    private static string? Token(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    private static double? Number(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out double number) ? number : null;

    private static uint? Id(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out uint id) ? id : null;

    private static bool? Flag(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out bool flag) ? flag : null;

    // The object a member holds, or an empty one when it holds none (or holds something else).
    private static JsonObject Child(JsonObject obj, string member) => obj[member] as JsonObject ?? new JsonObject();

    // The ids of a JSON array (the spools of compute_path); null when the node is absent or is not an array.
    private static uint[]? Ids(JsonNode? node)
    {
        if (node is not JsonArray array)
            return null;
        var ids = new List<uint>();
        foreach (JsonNode? item in array)
            if (item is JsonValue value && value.TryGetValue(out uint id))
                ids.Add(id);
        return ids.ToArray();
    }

    private static JsonArray IdArray(uint[] ids)
    {
        var array = new JsonArray();
        foreach (uint id in ids)
            array.Add(JsonValue.Create(id));
        return array;
    }

    // An unsigned 64-bit integer member (next_composition_id), or null when it is absent or not one.
    private static ulong? Unsigned(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out ulong number) ? number : null;

    // The composition of compositions.<id> as its record, or null when one of its required members is missing.
    private static CompositionParams? ReadComposition(JsonObject composition, uint id)
    {
        if (Token(composition, "name") is not string name || Id(composition, "frame") is not uint frame ||
            Id(composition, "layout") is not uint layout || Id(composition, "image") is not uint image)
            return null;
        return new CompositionParams(id, name, frame, layout, image, ReadPoint(Child(composition, "offset")),
            ReadGeometry(Child(composition, "geometry")), ReadAdjustments(Child(composition, "adjustments")));
    }

    private static CompositionPoint ReadPoint(JsonObject point) =>
        new CompositionPoint(Number(point, "x") ?? 0, Number(point, "y") ?? 0);

    private static CompositionCrop ReadCrop(JsonObject crop) => new CompositionCrop(
        Number(crop, "left") ?? 0, Number(crop, "top") ?? 0, Number(crop, "width") ?? 1, Number(crop, "height") ?? 1);

    private static CompositionGeometry ReadGeometry(JsonObject geometry) => new CompositionGeometry(
        Number(geometry, "rotation") ?? 0, Flag(geometry, "flip_horizontal") ?? false,
        Flag(geometry, "flip_vertical") ?? false, Number(geometry, "zoom") ?? 100, ReadPoint(Child(geometry, "pan")),
        ReadCrop(Child(geometry, "crop")), Token(geometry, "fit") ?? "rectangular",
        Token(geometry, "centring") ?? "subject");

    private static CompositionAdjustments ReadAdjustments(JsonObject adjustments) => new CompositionAdjustments(
        Number(adjustments, "brightness") ?? 0, Number(adjustments, "contrast") ?? 0, Number(adjustments, "gamma") ?? 1,
        Number(adjustments, "blur") ?? 0, (int?)Number(adjustments, "threshold"),
        Flag(adjustments, "grayscale") ?? false, Flag(adjustments, "invert") ?? false,
        Token(adjustments, "invert_mode") ?? "auto");

    // Sets the members of the composition object `entry` from `c`. Geometry and adjustments are closed objects,
    // so they are written whole; the members of the composition object itself that this class does not know
    // are kept.
    private static void FillComposition(JsonObject entry, CompositionParams c)
    {
        entry["name"] = c.Name;
        entry["frame"] = c.Frame;
        entry["layout"] = c.Layout;
        entry["offset"] = FillPoint(c.Offset);
        entry["image"] = c.Image;
        CompositionGeometry g = c.Geometry;
        entry["geometry"] = new JsonObject
        {
            ["rotation"] = g.Rotation,
            ["flip_horizontal"] = g.FlipHorizontal,
            ["flip_vertical"] = g.FlipVertical,
            ["zoom"] = g.Zoom,
            ["pan"] = FillPoint(g.Pan),
            ["crop"] = new JsonObject
            {
                ["left"] = g.Crop.Left,
                ["top"] = g.Crop.Top,
                ["width"] = g.Crop.Width,
                ["height"] = g.Crop.Height,
            },
            ["fit"] = g.Fit,
            ["centring"] = g.Centring,
        };
        CompositionAdjustments a = c.Adjustments;
        var adjustments = new JsonObject
        {
            ["brightness"] = a.Brightness,
            ["contrast"] = a.Contrast,
            ["gamma"] = a.Gamma,
            ["blur"] = a.Blur,
        };
        if (a.Threshold is int threshold)
            adjustments["threshold"] = threshold;
        adjustments["grayscale"] = a.Grayscale;
        adjustments["invert"] = a.Invert;
        adjustments["invert_mode"] = a.InvertMode;
        entry["adjustments"] = adjustments;
    }

    private static JsonObject FillPoint(CompositionPoint p) => new JsonObject { ["x"] = p.X, ["y"] = p.Y };

    // The frame, layout and image of a job object (compute_nails or compute_path) that names a composition are
    // copied from that composition (spec 007, D2): copied, never computed here. A composition the project does
    // not hold is left alone: the backend removes the member with a warning (ADR 0035).
    private static void DeriveFromComposition(JsonObject root, string job)
    {
        if (root[job] is not JsonObject members || Id(members, "composition") is not uint id ||
            root["compositions"] is not JsonObject compositions ||
            compositions[id.ToString(CultureInfo.InvariantCulture)] is not JsonObject composition)
            return;
        foreach (string member in new[] { "frame", "layout", "image" })
        {
            if (Id(composition, member) is uint value)
                members[member] = value;
        }
    }

    // The composition member of a job object of the project (compute_nails or compute_path), or null when none.
    private static uint? JobComposition(ProjectSession session, string job) =>
        ReadRoot(session)?[job] is JsonObject members ? Id(members, "composition") : null;

    // Sets the member to `value`, or removes it when `value` is null (nothing is chosen for it).
    private static void SetOrRemove(JsonObject obj, string member, JsonNode? value)
    {
        if (value == null)
            obj.Remove(member);
        else
            obj[member] = value;
    }
}
