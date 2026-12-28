// The compute parameters of the project (ADR 0025, amended by ADR 0026, ADR 0029 and spec 014): the entry compute.json.
// It is read through the session (ProjectSession.ReadEntry: the entry the editor holds, else the one of the saved
// file) and written the one way every page writes it: the whole text is checked and normalised against the items of
// the editor (ProjectSession.CheckJobsAsync, loomora_jobs_validate), then stored (ProjectSession.SetComputeAsync,
// loomora_editor_set_compute). A member this class does not edit is kept as it is. This file handles the Strings
// (strings.<id>: the path parameters, the support, the image, the spools and the placement of the image), the geometry,
// the adjustments of each image (images.<id>), the anchored sets of each image (the items, and their rules at anchored.<id>),
// the network mode (network.mode, the Network page)
// and the fill records of the nail placements.
// Source: docs/implementation/specs/014-string-tab/data-model.md and docs/implementation/specs/014-string-tab/contracts/compute-json.md, c-api.md sections 3 and 7.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// The motif of an anchored fill (spec 010, data-model section 2): its pattern and the parameters of that pattern. StepMm is the
// hatching step, or the spacing of triangulation and Eulerian path. Shape and CellSizeMm belong to polygonal patterns.
internal sealed record MotifParams(string Pattern, double AngleDeg, double StepMm, string Shape, double CellSizeMm);

// The object of the least_squares parameters of a String's compute object, written whichever algorithm is chosen.
internal sealed record LeastSquaresParams(double RegularisationLambda, bool NonNegative);

// The object of the metaheuristic parameters of a String's compute object, written whichever algorithm is chosen.
internal sealed record MetaheuristicParams(string Variant, int Iterations);

// The members of the compute object of a String (ADR 0026, point 1, ADR 0028, points 2 and 3, spec 014, research R5). `nail_count`
// is not one of them: the number of nails is the layout's or the anchored rules'. StartNail is null for the first nail of the
// layout (or the first anchored nail). The fill is not one of them: it is the motif of the anchored set of the String (FillCompute).
internal sealed record ComputePathParams(
    string Mode, string Algorithm, double MaxLengthM, double ErrorThresholdPct, uint? StartNail,
    int LineCount, string Resolution, string Engine, string Strategy,
    LeastSquaresParams LeastSquares, MetaheuristicParams Metaheuristic, uint Seed, bool CompareStrategies)
{
    // The values of a String that holds none of them (the defaults of the page, ADR 0028).
    public static ComputePathParams Default { get; } = new ComputePathParams(
        JobsEntry.ModePhoto, JobsEntry.Greedy, 300, 1, null, 3000,
        JobsEntry.StandardResolution, JobsEntry.AutoEngine, JobsEntry.Sequential,
        new LeastSquaresParams(0.1, false), new MetaheuristicParams(JobsEntry.GeneticVariant, 10000),
        42, false);
}

// A point of a String's placement: the pan, as fractions of the image (data-model.md, research R6).
internal sealed record PlacementPoint(double X, double Y);

// The crop of a String's placement: left and top from 0 to 1, width and height above 0, as fractions of the image after the turn.
internal sealed record PlacementCrop(double Left, double Top, double Width, double Height);

// The placement of a String on its image (strings.<id>.placement): the zoom in percent (5 to 2000), the pan and the crop.
internal sealed record StringPlacement(double ZoomPercent, PlacementPoint Pan, PlacementCrop Crop);

// The geometry of an image (images.<id>.geometry): the turn in degrees and the two mirrors. The turn is stored in [-180, 180], as typed.
internal sealed record ImageGeometry(double RotationDeg, bool FlipHorizontal, bool FlipVertical);

// The adjustments of an image (images.<id>.adjustments, ADR 0025), with the keys and ranges of the core. Threshold is null while
// its step is off. InvertMode is "auto" or "manual".
internal sealed record ImageAdjustments(
    double Brightness, double Contrast, double Gamma, double Blur, int? Threshold, bool Grayscale, bool Invert, string InvertMode);

// An anchored nail set of an image (ADR 0048): an item of the project, with its name. Its rules are in compute.json (anchored.<id>).
internal sealed record AnchoredSet(uint Id, string Name, uint Image)
{
    // The combo items of the pages show the name of a set.
    public override string ToString() => Name;
}

// An anchored set as the read API lists it (loomora_project_anchored_json): its identity, and the placement token of its rules, null
// while the set has none. The Images warnings read these, so they need no editor.
internal sealed record AnchoredSetEntry(uint Id, string Name, uint Image, string? Placement);

// The rules of an anchored set (anchored.<id> of compute.json, spec 014 data-model.md): the fill, whose Count is the maximum number
// of nails, and the minimum distance and the diameter of the nails.
internal sealed record AnchoredRules(ComputeNailsParams Fill, double MinDistanceMm, double NailDiameterMm);

// The fill of an anchored set that a type change reset: the set and the placement it had before the reset (ADR 0046 point 6).
internal sealed record AnchoredReset(uint Set, string FromPlacement);

// The nail source of an anchored set: BlockedBy the Strings that use it.
internal sealed record AnchoredSetSource(uint Id, IReadOnlyList<(uint Id, string Name)> BlockedBy);

// The nail source of an image: Anchored when it has an anchored set, BlockedBy the Strings that use one of its sets, and Sets its
// anchored sets in ascending identifier order.
internal sealed record ImageSource(
    bool Anchored, IReadOnlyList<(uint Id, string Name)> BlockedBy, IReadOnlyList<AnchoredSetSource> Sets);

// The nail sources of the images of the project, by identifier.
internal sealed record NailSources(IReadOnlyDictionary<uint, ImageSource> Images);

// A String of the project (compute.json strings.<id>, spec 014). Id is 0 for a String not saved yet: the project gives it the next
// identifier. Frame, Layout, Anchored and Image name items of the project. Layout is null when the String has no fixed nails, and
// Anchored is null when it uses no anchored set. A String holds at most one of them (the core refuses both). ResultName is empty
// when the name is absent in the file.
internal sealed record StringParams(
    uint Id, string Name, uint Frame, uint? Layout, uint? Anchored, uint Image, StringPlacement Placement,
    IReadOnlyList<uint> Spools, ComputePathParams Compute, string ResultName)
{
    // The combo items of the pages show the name of a String (the other items of the pages do too).
    public override string ToString() => Name;
}

// The parameters of one nails placement (spec 011, section H, spec 014): the fill of an anchored set, or of a
// fixed nail set. Frame, Layout and Image name its items, and ComputedName names the computed nails of a run. Image is null when
// the project has no image. BlackWhiteThreshold is null when the fill holds none (the page then computes the automatic threshold).
// Motif is the object of a motif fill (spec 010), null for the other placements. Seed is 16 lowercase hexadecimal digits (ADR 0033),
// null while the run has none. Outline is the top-level outline flag of a run: true only for a grid combined with its outline.
internal sealed record ComputeNailsParams(
    uint Frame, uint Layout, uint? Image, string Placement, string Detector, int LowThreshold, int HighThreshold,
    int? BlackWhiteThreshold, string DensityMethod, double DensityPercent, string MeshMethod, double GridSpacingMm, bool Contours,
    string ComputedName, int Count, string? Seed, JsonObject? Motif, bool Outline)
{
    // The values of a fill the project does not hold yet (the defaults of the page, ADR 0028, point 1).
    public static ComputeNailsParams Default { get; } = new ComputeNailsParams(
        0, 0, null, JobsEntry.PlacementOutline, "canny", 50, 150, null, "voronoi_halftoning", 50, "adaptive_grid", 10, true,
        "Computed nails", 200, null, null, false);
}

internal static class JobsEntry
{
    // The entry of the project and the closed token lists the pages use.
    internal const string EntryName = "compute.json";
    internal const string Sequential = "sequential";
    // The network mode: "local" is the only one the project accepts (network.mode, ADR 0025).
    internal const string LocalNetwork = "local";

    // The drawing mode of a String (ADR 0026 and the owner's decision of 2026-11-24).
    internal const string ModePhoto = "photo";
    internal const string ModeVector = "vector";
    // The algorithm of a String.
    internal const string Greedy = "greedy";
    internal const string LeastSquares = "least_squares";
    internal const string Metaheuristic = "metaheuristic";
    // The fill pattern of a String. "none" is the value for a photograph.
    internal const string NoFillPattern = "none";
    internal const string HatchingPattern = "hatching";
    internal const string PolygonalPattern = "polygonal_patterns";
    internal const string TriangulationPattern = "triangulation";
    // The defaults of the polygonal shape and of the metaheuristic variant (ADR 0028).
    internal const string SquaresShape = "squares";
    internal const string GeneticVariant = "genetic_algorithm";
    internal const string StandardResolution = "standard";
    internal const string AutoEngine = "auto";
    // The fill placements (anchored rules and fixed nail sets).
    internal const string PlacementOutline = "outline";
    internal const string PlacementEdge = "edge";
    internal const string PlacementDensity = "density";
    internal const string PlacementMesh = "mesh";
    internal const string PlacementMotif = "motif";
    // The anchored placements, in the order of the Anchored nails fill list. Each one names the object of its placement too.
    private static readonly string[] AnchoredPlacements = { PlacementEdge, PlacementDensity, PlacementMesh, PlacementMotif };

    private const string NoTypeReason = "Choose the image type first.";
    private const string EmptyEntry = "{\"version\":1}";
    private const string Unchanged = "The project is unchanged.";
    // The capacity of the reason text of loomora_fill_check (NUL-terminated).
    private const int ReasonCapacity = 512;

    // The kind token of a nail in the layout form, from the kind of a loomora_nail: 1 boundary, 2 exclusion boundary, 3 interior.
    private static string NailKindName(uint kind) => kind switch
    {
        1 => "boundary",
        2 => "exclusion_boundary",
        3 => "interior",
        _ => throw new ArgumentOutOfRangeException(nameof(kind), kind, "The nail kind is not 1, 2 or 3."),
    };

    // One change of the entry at a time: a change reads the entry, awaits the editor and the check, then stores.
    private static readonly SemaphoreSlim Gate = new SemaphoreSlim(1, 1);

    // ---- Strings (spec 014) ----

    // The Strings of the project, in the order of the file. An entry that cannot be read is left out.
    public static IReadOnlyList<StringParams> Strings(ProjectSession session) =>
        ReadRoot(session) is JsonObject root ? ReadStrings(root) : Array.Empty<StringParams>();

    // Whether the stored String `id` holds the compute member `member` (strings.<id>.compute.<member>). A member it lacks reads as
    // the page's fallback in Strings, so the page asks the core for its default instead (StringDefaultsOf).
    public static bool HoldsComputeMember(ProjectSession session, uint id, string member) =>
        ReadRoot(session) is JsonObject root && root["strings"] is JsonObject strings
        && strings[id.ToString(CultureInfo.InvariantCulture)] is JsonObject item
        && Child(item, "compute")[member] is not null;

    // The Strings of compute.json (strings.<id>). An entry that cannot be read is left out.
    internal static IReadOnlyList<StringParams> ReadStrings(JsonObject root)
    {
        var list = new List<StringParams>();
        if (root["strings"] is not JsonObject strings)
            return list;
        foreach (KeyValuePair<string, JsonNode?> entry in strings)
        {
            if (uint.TryParse(entry.Key, NumberStyles.None, CultureInfo.InvariantCulture, out uint id) &&
                entry.Value is JsonObject item && ReadString(id, item) is StringParams read)
                list.Add(read);
        }
        return list;
    }

    // Sets strings.<id> of compute.json from `s`. The members of the String object that this class does not know are kept.
    internal static void SetString(JsonObject root, StringParams s)
    {
        if (root["strings"] is not JsonObject strings)
        {
            strings = new JsonObject();
            root["strings"] = strings;
        }
        string key = Key(s.Id);
        if (strings[key] is not JsonObject entry)
        {
            entry = new JsonObject();
            strings[key] = entry;
        }
        WriteString(entry, s, SetMotif(root, s.Anchored));
    }

    // Saves a String: strings.<id> takes the members of `s`. A new String (Id 0) takes next_string_id, which then moves past it and
    // never decreases. The backend checks the whole text: a refusal, such as a duplicate name, passes through with its field.
    // Returns the identifier saved, or null when nothing was saved.
    public static async Task<(SessionResult Result, string? Problem, uint? Id)> SaveStringAsync(ProjectSession session, StringParams s)
    {
        ulong next = Unsigned(ReadRoot(session) ?? new JsonObject(), "next_string_id") ?? 1;
        if (s.Id == 0 && next > uint.MaxValue)
        {
            string exhausted = "next_string_id: no String identifier is left.";
            return (SessionResult.Fail(Native.ErrInvalidItem, exhausted, Unchanged), exhausted, null);
        }
        uint id = s.Id == 0 ? (uint)next : s.Id;
        (SessionResult result, string? problem) = await UpdateAsync(session, root =>
        {
            SetString(root, s with { Id = id });
            if (s.Layout is uint layout)
                EnsureLayoutParameters(root, layout);
            ulong after = Unsigned(root, "next_string_id") ?? 1;
            root["next_string_id"] = JsonValue.Create(Math.Max(after, (ulong)id + 1));
        });
        // The recent list shows the thumbnail of the project: it is brought up to date with the String saved.
        if (result.Succeeded)
            session.RefreshRecentThumbnail();
        return (result, problem, result.Succeeded ? (uint?)id : null);
    }

    // Renames a String: strings.<id>.name takes `name`. The backend refuses an empty name and a name another String has.
    public static Task<(SessionResult Result, string? Problem)> RenameStringAsync(ProjectSession session, uint id, string name) =>
        UpdateStringAsync(session, id, entry => entry["name"] = name);

    // Deletes a String. Its results stay. next_string_id keeps its value, so the identifier is never reused.
    public static Task<(SessionResult Result, string? Problem)> DeleteStringAsync(ProjectSession session, uint id) =>
        UpdateAsync(session, root =>
        {
            if (root["strings"] is JsonObject strings)
                strings.Remove(Key(id));
        });

    // The path request of a String (contracts/c-api.md section 1): the String by its id, its spools and the members of its compute
    // object. The frame, the layout and the image come from the String, so the request holds none of them.
    public static string RequestFor(ProjectSession session, StringParams s) =>
        RequestText(ReadRoot(session), s, GpuInfo.Shared.RequestAdapter);

    // The request of `s` with the fill of its anchored set in `root` (null when there is no entry), naming the GPU adapter
    // `gpuAdapter` (null for the default, the system GPU).
    internal static string RequestText(JsonObject? root, StringParams s, string? gpuAdapter = null)
    {
        var request = new JsonObject();
        FillCompute(request, s, SetMotif(root, s.Anchored));
        request["string"] = s.Id;
        request["spools"] = IdArray(s.Spools);
        if (gpuAdapter != null)
            request["gpu_adapter"] = gpuAdapter;
        return request.ToJsonString();
    }

    // The default maximum length (metres) and number of lines of a String, from the core (loomora_jobs_string_defaults), for the
    // members the String holds no value for. Both are null when there is no open editor or when the core cannot read the String.
    public static unsafe (double? MaxLengthM, int? LineCount) StringDefaultsOf(ProjectSession session, StringParams s)
    {
        if (!session.HasEditor)
            return (null, null);
        var entry = new JsonObject();
        WriteString(entry, s, SetMotif(ReadRoot(session), s.Anchored));
        string json = entry.ToJsonString();
        string? text = PathComputationSession.ReadText((buffer, capacity) =>
            Native.JobsStringDefaults(json, session.EditorHandle, buffer, capacity));
        if (text == null || JsonNode.Parse(text) is not JsonObject defaults)
            return (null, null);
        return (Number(defaults, "max_length_m"), (int?)Number(defaults, "line_count"));
    }

    // Writes the members of a String into its object: name, frame, layout and anchored set (each only when it has one), image,
    // placement, spools and the compute object. The members of the object this class does not know are kept.
    private static void WriteString(JsonObject entry, StringParams s, JsonObject? motif)
    {
        entry["name"] = s.Name;
        entry["frame"] = s.Frame;
        SetOrRemove(entry, "layout", s.Layout is uint layout ? JsonValue.Create(layout) : null);
        SetOrRemove(entry, "anchored", s.Anchored is uint set ? JsonValue.Create(set) : null);
        entry["image"] = s.Image;
        entry["placement"] = PlacementObject(s.Placement);
        entry["spools"] = IdArray(s.Spools);
        JsonObject compute = entry["compute"] as JsonObject ?? new JsonObject();
        FillCompute(compute, s, motif);
        entry["compute"] = compute;
    }

    // The String object of a placement: the zoom, and the pan and the crop as fractions of the image.
    private static JsonObject PlacementObject(StringPlacement placement) => new JsonObject
    {
        ["zoom"] = placement.ZoomPercent,
        ["pan"] = new JsonObject { ["x"] = placement.Pan.X, ["y"] = placement.Pan.Y },
        ["crop"] = new JsonObject
        {
            ["left"] = placement.Crop.Left,
            ["top"] = placement.Crop.Top,
            ["width"] = placement.Crop.Width,
            ["height"] = placement.Crop.Height,
        },
    };

    // The String of strings.<id>, or null when its name, frame or image is missing.
    private static StringParams? ReadString(uint id, JsonObject entry)
    {
        if (Token(entry, "name") is not string name || Id(entry, "frame") is not uint frame ||
            Id(entry, "image") is not uint image)
            return null;
        JsonObject compute = Child(entry, "compute");
        return new StringParams(id, name, frame, Id(entry, "layout"), Id(entry, "anchored"), image,
                                ReadPlacement(Child(entry, "placement")), Ids(entry["spools"]) ?? Array.Empty<uint>(),
                                ReadCompute(compute), Token(compute, "result_name") ?? string.Empty);
    }

    private static StringPlacement ReadPlacement(JsonObject placement) => new StringPlacement(
        Number(placement, "zoom") ?? 100, ReadPoint(Child(placement, "pan")), ReadCrop(Child(placement, "crop")));

    private static PlacementPoint ReadPoint(JsonObject point) => new PlacementPoint(Number(point, "x") ?? 0, Number(point, "y") ?? 0);

    private static PlacementCrop ReadCrop(JsonObject crop) => new PlacementCrop(
        Number(crop, "left") ?? 0, Number(crop, "top") ?? 0, Number(crop, "width") ?? 1, Number(crop, "height") ?? 1);

    // The members of a compute object, and the defaults for the members it does not hold.
    private static ComputePathParams ReadCompute(JsonObject compute)
    {
        ComputePathParams defaults = ComputePathParams.Default;
        uint? start = compute["start_nail"] is JsonValue value && value.TryGetValue(out uint nail) ? nail : null;
        JsonObject leastSquares = Child(compute, "least_squares");
        JsonObject metaheuristic = Child(compute, "metaheuristic");
        return new ComputePathParams(
            Token(compute, "mode") ?? defaults.Mode, Token(compute, "algorithm") ?? defaults.Algorithm,
            Number(compute, "max_length_m") ?? defaults.MaxLengthM,
            Number(compute, "error_threshold_pct") ?? defaults.ErrorThresholdPct, start,
            (int?)Number(compute, "line_count") ?? defaults.LineCount,
            Token(compute, "resolution") ?? defaults.Resolution, Token(compute, "engine") ?? defaults.Engine,
            Token(compute, "strategy") ?? defaults.Strategy,
            new LeastSquaresParams(
                Number(leastSquares, "regularisation_lambda") ?? defaults.LeastSquares.RegularisationLambda,
                Flag(leastSquares, "non_negative") ?? defaults.LeastSquares.NonNegative),
            new MetaheuristicParams(Token(metaheuristic, "variant") ?? defaults.Metaheuristic.Variant,
                                    (int?)Number(metaheuristic, "iterations") ?? defaults.Metaheuristic.Iterations),
            Id(compute, "seed") ?? defaults.Seed, Flag(compute, "compare_strategies") ?? defaults.CompareStrategies);
    }

    // The motif of an anchored set of the project, for the String page (null when there is none).
    internal static JsonObject? SetMotifOf(ProjectSession session, uint? set) => SetMotif(ReadRoot(session), set);

    // The motif of the anchored set `set` of a compute.json object (anchored.<id>.motif). Null for no set, and for a set that places its
    // nails another way (edge, density or mesh): its String is a photograph, with no fill.
    private static JsonObject? SetMotif(JsonObject? root, uint? set) =>
        set is uint id && AnchoredSetObjectOf(root, id) is JsonObject rules && Token(rules, "placement") == PlacementMotif
            ? rules["motif"] as JsonObject
            : null;

    // Sets the members of the compute object of a String: the parameters of `s.Compute` and result_name, removed when it is empty.
    // The fill is the pattern of `motif`, the motif of the anchored set of the String, or none without one. The object of the chosen
    // pattern takes the values of the motif over its stored object, and the objects of the other patterns are kept as stored. The
    // members this class does not know are kept.
    private static void FillCompute(JsonObject compute, StringParams s, JsonObject? motif)
    {
        ComputePathParams p = s.Compute;
        string fill = motif == null ? NoFillPattern : ImagesPage.MotifPatternOf(motif);
        compute["mode"] = p.Mode;
        compute["algorithm"] = p.Algorithm;
        compute["fill_pattern"] = fill;
        compute["max_length_m"] = p.MaxLengthM;
        compute["error_threshold_pct"] = p.ErrorThresholdPct;
        uint? start = StringNailRules.StartNailOf(new NailChoice(s.Layout, s.Anchored), p.StartNail);
        compute["start_nail"] = start.HasValue ? JsonValue.Create(start.Value) : null;
        compute["line_count"] = p.LineCount;
        compute["resolution"] = p.Resolution;
        compute["engine"] = p.Engine;
        compute["strategy"] = p.Strategy;
        compute["seed"] = p.Seed;
        compute["compare_strategies"] = p.CompareStrategies;
        SetOrRemove(compute, "result_name", string.IsNullOrEmpty(s.ResultName) ? null : JsonValue.Create(s.ResultName));
        if (fill == HatchingPattern)
            compute[HatchingPattern] = MergedObject(compute[HatchingPattern], new JsonObject
            {
                ["angle_deg"] = ImagesPage.MotifAngleOf(motif),
                ["step_mm"] = ImagesPage.MotifStepOf(motif) ?? ImagesPage.DefaultMotifStepMm,
            });
        if (fill == PolygonalPattern)
            compute[PolygonalPattern] = MergedObject(compute[PolygonalPattern], new JsonObject
            {
                ["shape"] = ImagesPage.MotifShapeOf(motif),
                ["cell_size_mm"] = ImagesPage.MotifCellOf(motif),
            });
        if (fill == TriangulationPattern)
            compute[TriangulationPattern] = MergedObject(compute[TriangulationPattern], new JsonObject
            {
                ["spacing_mm"] = ImagesPage.MotifStepOf(motif) ?? ImagesPage.DefaultMotifStepMm,
            });
        compute[LeastSquares] = new JsonObject
        {
            ["regularisation_lambda"] = p.LeastSquares.RegularisationLambda,
            ["non_negative"] = p.LeastSquares.NonNegative,
        };
        compute[Metaheuristic] = new JsonObject
        {
            ["variant"] = p.Metaheuristic.Variant,
            ["iterations"] = p.Metaheuristic.Iterations,
        };
    }

    // Gives the layout of a String its parameters in layouts.<id> when the entry has none: the backend takes the minimum step from
    // there (loomora_path_validate). An entry that exists is kept as it is.
    private static void EnsureLayoutParameters(JsonObject root, uint layout)
    {
        JsonObject layouts = root["layouts"] as JsonObject ?? new JsonObject();
        string key = Key(layout);
        if (layouts[key] is JsonObject)
            return;
        layouts[key] = new JsonObject
        {
            ["min_distance_mm"] = LayoutStore.DefaultMinDistanceMm,
            ["nail_diameter_mm"] = LayoutStore.DefaultNailDiameterMm,
        };
        root["layouts"] = layouts;
    }

    // Changes the String `id` with `change`. A String the project does not hold is refused.
    private static async Task<(SessionResult Result, string? Problem)> UpdateStringAsync(ProjectSession session, uint id,
                                                                                       Action<JsonObject> change)
    {
        string key = Key(id);
        bool found = false;
        (SessionResult result, string? problem) = await UpdateAsync(session, root =>
        {
            if (root["strings"] is JsonObject strings && strings[key] is JsonObject entry)
            {
                change(entry);
                found = true;
            }
        });
        if (!found && result.Succeeded)
        {
            string missing = "This String is not in the project.";
            return (SessionResult.Fail(Native.ErrNotFound, missing, Unchanged), missing);
        }
        return (result, problem);
    }

    // The containment of a layout of `frame` at `candidate` (mm), the offset the layout holds being `stored`
    // (CompositionFitBackend.CheckAt). Synchronous, as the stage asks it on each move: it is refused while another operation
    // runs, since a save reads the editor on a worker thread. The editor must exist (EnsureEditorAsync).
    public static CompositionFitAnswer CheckOffset(ProjectSession session, uint frame, uint layout, (double X, double Y) stored,
                                                   (double X, double Y) candidate)
    {
        if (session.IsBusy || session.State == SessionState.Saving)
            return new CompositionFitAnswer(false, string.Empty, "Another operation is in progress.");
        return CompositionFitBackend.CheckAt(session, frame, layout, stored, candidate);
    }

    // ---- images (spec 014, data-model.md) ----

    // The image type of an image (images.<id>.adjustments.type: "solid_shapes" or "photograph"), or null.
    public static string? ImageType(ProjectSession session, uint image) =>
        Token(Child(ImageRecordOf(session, image), "adjustments"), "type");

    // The geometry of an image (images.<id>.geometry), or the defaults when the project holds none.
    public static ImageGeometry ImageGeometryOf(ProjectSession session, uint image) =>
        ReadGeometry(Child(ImageRecordOf(session, image), "geometry"));

    // Saves the geometry of an image (images.<id>.geometry). The backend keeps the turn as typed, from -180 to 180.
    public static Task<(SessionResult Result, string? Problem)> SetImageGeometryAsync(ProjectSession session, uint image,
                                                                                    ImageGeometry geometry) =>
        UpdateAsync(session, root => ImageRecordOrNew(root, image)["geometry"] = new JsonObject
        {
            ["rotation"] = geometry.RotationDeg,
            ["flip_horizontal"] = geometry.FlipHorizontal,
            ["flip_vertical"] = geometry.FlipVertical,
        });

    // The adjustments of an image (images.<id>.adjustments), or the defaults when the project holds none.
    public static ImageAdjustments ImageAdjustmentsOf(ProjectSession session, uint image) =>
        ReadAdjustments(Child(ImageRecordOf(session, image), "adjustments"));

    // Saves the adjustments of an image. The type and the mode of the image are kept.
    public static Task<(SessionResult Result, string? Problem)> SetImageAdjustmentsAsync(ProjectSession session, uint image,
                                                                                       ImageAdjustments adjustments) =>
        UpdateAsync(session, root =>
        {
            JsonObject record = ImageRecordOrNew(root, image);
            JsonObject members = record["adjustments"] as JsonObject ?? new JsonObject();
            FillAdjustments(members, adjustments);
            record["adjustments"] = members;
        });

    // The anchored sets of the project, in ascending identifier order: the items of kind LOOMORA_KIND_ANCHORED of the editor.
    // Empty when the editor is not open.
    public static unsafe IReadOnlyList<AnchoredSet> AnchoredSetsOf(ProjectSession session)
    {
        if (!session.HasEditor)
            return Array.Empty<AnchoredSet>();
        string? text = PathComputationSession.ReadText((buffer, capacity) =>
            Native.EditorItemsJson(session.EditorHandle, Native.KindAnchored, buffer, capacity));
        return text == null ? Array.Empty<AnchoredSet>() : ParseAnchoredSets(text);
    }

    // The anchored sets of the project file, in ascending identifier order, from the read API. Empty when no project is open, and null
    // when the read fails. The editor is not opened.
    public static unsafe IReadOnlyList<AnchoredSetEntry>? AnchoredSetEntriesOf(ProjectSession session)
    {
        nint reader = session.ReaderHandle;
        if (reader == 0)
            return Array.Empty<AnchoredSetEntry>();
        string? text = PathComputationSession.ReadText((buffer, capacity) => Native.ProjectAnchoredJson(reader, buffer, capacity));
        return text == null ? null : ParseAnchoredListing(text);
    }

    // The rules of an anchored set (anchored.<id> of compute.json), or null when the set has none.
    public static AnchoredRules? AnchoredRulesOf(ProjectSession session, uint set) =>
        AnchoredSetObjectOf(ReadRoot(session), set) is JsonObject rules ? ReadAnchoredRules(rules) : null;

    // Saves the rules of an anchored set (anchored.<id> of compute.json, with the image of the set), or removes them with null.
    // Removing the rules of a set the project does not hold changes nothing.
    public static Task<(SessionResult Result, string? Problem)> SetAnchoredRulesAsync(ProjectSession session, AnchoredSet set,
                                                                                    AnchoredRules? rules) =>
        UpdateAsync(session, root =>
        {
            if (rules != null)
                AnchoredObjectOrNew(root)[Key(set.Id)] = AnchoredSetObject(set, rules);
            else if (root["anchored"] is JsonObject sets)
                sets.Remove(Key(set.Id));
        });

    // Sets the type of an image (images.<id>.adjustments.type, spec 014 FR-016). The core resets each anchored fill of the image that
    // the new type forbids to Edge, with the Edge defaults of the core. Resets lists the sets it reset, each with the placement it had.
    public static async Task<(SessionResult Result, string? Problem, IReadOnlyList<AnchoredReset> Resets)> SetImageTypeAsync(
        ProjectSession session, uint image, string type)
    {
        await Gate.WaitAsync();
        try
        {
            SessionResult ensured = await session.EnsureEditorAsync();
            if (!ensured.Succeeded)
                return (ensured, null, Array.Empty<AnchoredReset>());
            string current = Text(session) ?? EmptyEntry;
            (string? next, string refusal) = ImageTypeText(current, image, type);
            if (next == null)
                return (SessionResult.Fail(Native.ErrInvalidItem, refusal, Unchanged), refusal, Array.Empty<AnchoredReset>());
            JobsCheck check = await session.CheckJobsAsync(next);
            if (!check.Succeeded || check.Normalised == null)
                return (SessionResult.Fail(Native.ErrInvalidItem, check.Message, Unchanged), check.Message, Array.Empty<AnchoredReset>());
            string normalised = Encoding.UTF8.GetString(check.Normalised);
            if (normalised == current)
                return (SessionResult.Ok(), null, Array.Empty<AnchoredReset>());
            IReadOnlyList<AnchoredReset> resets = AnchoredResets(current, normalised, image);
            SessionResult stored = await session.SetComputeAsync(check.Normalised);
            return (stored, null, stored.Succeeded ? resets : Array.Empty<AnchoredReset>());
        }
        finally
        {
            Gate.Release();
        }
    }

    // The anchored fills of an image type, in the order of the Anchored nails list: whether each one is allowed and the reason when
    // it is not, from the core fill table. Without a type, every fill is refused.
    public static IReadOnlyList<FillAvailability> AnchoredFillsFor(string? imageType)
    {
        var fills = new List<FillAvailability>();
        foreach (string placement in AnchoredPlacements)
        {
            if (imageType == null)
            {
                fills.Add(new FillAvailability(placement, false, NoTypeReason, false));
                continue;
            }
            (bool allowed, string reason) = FillAllowed(imageType, placement);
            fills.Add(new FillAvailability(placement, allowed, reason, false));
        }
        return fills;
    }

    // The nail sources of the frames and images of the project (spec 014, FR-007, FR-014a, FR-020, contracts/c-api.md section 3), for the
    // dropdowns and the fills. Empty when the editor is not open: no item is known then, and the backend checks the store anyway.
    public static unsafe NailSources NailSourcesOf(ProjectSession session)
    {
        if (!session.HasEditor)
            return EmptySources();
        string json = Text(session) ?? EmptyEntry;
        string? text = PathComputationSession.ReadText((buffer, capacity) =>
            Native.JobsNailSources(json, session.EditorHandle, buffer, capacity));
        return text == null ? EmptySources() : ParseNailSources(text);
    }

    // ---- network ----

    // The network mode of the project ("local", the only one accepted), or null when the entry does not hold one yet.
    public static string? NetworkMode(ProjectSession session) =>
        ReadRoot(session)?["network"] is JsonObject network ? Token(network, "mode") : null;

    // Whether the Network page writes `chosen` as the network mode: the member is absent, or holds another mode.
    public static bool NetworkModeNeedsWrite(string? stored, string chosen) => stored != chosen;

    // Saves the network mode in network.mode (only "local" is accepted, ADR 0025). The other members of network are kept.
    public static Task<(SessionResult Result, string? Problem)> SetNetworkModeAsync(ProjectSession session, string mode) =>
        UpdateAsync(session, root =>
        {
            root["version"] = 1;
            if (root["network"] is JsonObject network)
                network["mode"] = mode;
            else
                root["network"] = new JsonObject { ["mode"] = mode };
        });

    // ---- fills of the nail placements (spec 011, section H) ----

    // Whether a fill reads the image, so that its nails are computed when needed and not stored (ADR 0044, point 3).
    internal static bool ReadsImage(ComputeNailsParams fill) =>
        fill.Placement is PlacementEdge or PlacementDensity or PlacementMotif || (fill.Placement == PlacementMesh && fill.Contours);

    // The nails of the `nails` member: each nail in the layout form of nails.json (id, x, y, diameter, kind), as the codec reads it.
    internal static JsonArray NailsArray(IReadOnlyList<Native.LoomoraNail> nails)
    {
        var array = new JsonArray();
        foreach (Native.LoomoraNail nail in nails)
        {
            array.Add(new JsonObject
            {
                ["id"] = nail.Id,
                ["x"] = nail.X,
                ["y"] = nail.Y,
                ["diameter"] = nail.Diameter,
                ["kind"] = NailKindName(nail.Kind),
            });
        }
        return array;
    }

    // The motif object of a fill (spec 010, data-model section 2): the pattern, and the object of each pattern it keeps, with the members
    // the core parser reads (core/src/placement/motif.cpp). The object of `motif` is written under its pattern. The objects of the other
    // patterns are kept from `stored`, the motif the fill held before. Throws for a pattern the pages do not offer (a caller error).
    internal static JsonObject MotifObject(MotifParams motif, JsonObject? stored = null)
    {
        JsonObject parameters = motif.Pattern switch
        {
            "hatching" => new JsonObject { ["angle_deg"] = motif.AngleDeg, ["step_mm"] = motif.StepMm },
            "triangulation" or "eulerian_path" => new JsonObject { ["spacing_mm"] = motif.StepMm },
            "polygonal_patterns" => new JsonObject { ["shape"] = motif.Shape, ["cell_size_mm"] = motif.CellSizeMm },
            _ => throw new ArgumentOutOfRangeException(nameof(motif), motif.Pattern, "The motif pattern is not one the pages offer."),
        };
        JsonObject result = stored is null ? new JsonObject() : CopyObject(stored);
        result["pattern"] = motif.Pattern;
        result[motif.Pattern] = parameters;
        return result;
    }

    // The motif object a run takes: the chosen pattern, and the object of that pattern alone. The objects of the other patterns stay in the
    // stored motif.
    internal static JsonObject ChosenMotifOf(JsonObject motif)
    {
        string pattern = ImagesPage.MotifPatternOf(motif);
        var chosen = new JsonObject { ["pattern"] = pattern };
        if (motif[pattern] is JsonObject parameters)
            chosen[pattern] = CopyObject(parameters);
        return chosen;
    }

    // A copy of a JSON object. A JSON node has one parent, so a stored object is copied before it is written elsewhere.
    internal static JsonObject CopyObject(JsonObject source) => JsonNode.Parse(source.ToJsonString()) as JsonObject ?? new JsonObject();

    // The stored object `stored` with the members of `values` written over it. The members that `values` does not name are kept.
    private static JsonObject MergedObject(JsonNode? stored, JsonObject values)
    {
        JsonObject merged = stored is JsonObject existing ? CopyObject(existing) : new JsonObject();
        foreach (KeyValuePair<string, JsonNode?> member in values)
            merged[member.Key] = member.Value?.DeepClone();
        return merged;
    }

    // The edge object of an edge fill: the detector, the two thresholds, and the black and white threshold when it is set.
    private static JsonObject EdgeObject(ComputeNailsParams parameters)
    {
        var edge = new JsonObject
        {
            ["detector"] = parameters.Detector,
            ["low_threshold"] = parameters.LowThreshold,
            ["high_threshold"] = parameters.HighThreshold,
        };
        if (parameters.BlackWhiteThreshold is int blackWhite)
            edge["black_white_threshold"] = blackWhite;
        return edge;
    }

    // The density object of a density fill: the method and the percent.
    private static JsonObject DensityObject(ComputeNailsParams parameters) => new JsonObject
    {
        ["method"] = parameters.DensityMethod,
        ["percent"] = parameters.DensityPercent,
    };

    // The mesh object of a mesh fill: the method and the grid spacing, without the contours member.
    private static JsonObject MeshObject(ComputeNailsParams parameters) => new JsonObject
    {
        ["method"] = parameters.MeshMethod,
        ["grid_spacing_mm"] = parameters.GridSpacingMm,
    };

    // The fill object of a placement (spec 011, section H): the placement, the count, the seed and the object of the placement
    // (edge, density, mesh or motif). The frame, layout, image and computed name are not part of it.
    internal static JsonObject FillObject(ComputeNailsParams parameters)
    {
        var fill = new JsonObject
        {
            ["placement"] = parameters.Placement,
            ["count"] = parameters.Count,
            ["seed"] = parameters.Seed ?? throw new InvalidOperationException("A fill needs a seed."),
        };
        switch (parameters.Placement)
        {
            case PlacementEdge:
                fill["edge"] = EdgeObject(parameters);
                break;
            case PlacementDensity:
                fill["density"] = DensityObject(parameters);
                break;
            case PlacementMesh:
                {
                    JsonObject mesh = MeshObject(parameters);
                    mesh["contours"] = parameters.Contours;
                    fill["mesh"] = mesh;
                }
                break;
            case PlacementMotif:
                fill["motif"] = ChosenMotifOf(parameters.Motif ?? throw new InvalidOperationException("A motif fill needs its motif object."));
                break;
        }
        return fill;
    }

    // A new seed: 8 of the system random bytes, as 16 lowercase hex digits (research R12).
    internal static string NewSeed() => Convert.ToHexString(RandomBytes.Get16(), 0, 8).ToLowerInvariant();

    // The parameters of the placement check and run as JSON (contracts/c-api-placement.md, Check): the fill, the frame, the layout and
    // the computed name, the image left out when there is no image, and the minimum distance and the nail diameter of the layout
    // (data-model.md, sections 1 and 2). A motif is sent as the motif request (method "motif"). With an image, its type
    // ("solid_shapes" or "photograph") is sent too: the core requires it for edge and for the contours of a mesh. The member
    // support_edge_rule is written only when supportEdgeRule is false (the core's default is true, the member absent). False turns
    // off the minimum distance to the outline, for an outline that is no support, such as the frame of the anchored nails preview.
    // The nails keep the minimum distance between nails and still lie in the outline.
    internal static string PlacementJson(ComputeNailsParams parameters, LayoutParams layout, bool hasImage,
                                         (double X, double Y)? layoutOffset = null, string? imageType = null,
                                         bool supportEdgeRule = true)
    {
        JsonObject json = FillObject(parameters);
        json["frame"] = parameters.Frame;
        json["layout"] = parameters.Layout;
        SetOrRemove(json, "image", parameters.Image.HasValue ? JsonValue.Create(parameters.Image.Value) : null);
        SetOrRemove(json, "image_type", hasImage && imageType != null ? JsonValue.Create(imageType) : null);
        if (!hasImage)
            json.Remove("image");
        json["computed_name"] = parameters.ComputedName;
        // The outline of the interior fill: the core puts nails on the outline of the nailing area, with either method.
        if (parameters.Outline)
            json["outline"] = true;
        if (parameters.Placement == PlacementMotif)
            json["method"] = PlacementMotif;
        json["min_distance_mm"] = layout.MinDistanceMm;
        json["nail_diameter_mm"] = layout.NailDiameterMm;
        // The limits of the layout: the backend refuses a count above the maximum and drops the nails outside the nailing area.
        if (layout.MaxNails > 0)
            json["max_nails"] = layout.MaxNails;
        if (layout.NailingAreaJson != null && JsonNode.Parse(layout.NailingAreaJson) is JsonObject nailingArea)
            json["shape"] = nailingArea;
        // The offset of the layout on its support, given by the caller when the layout is not stored yet or has changed: the core
        // shifts the support by it (layout_offset). Without it the core uses the stored offset of the layout.
        if (layoutOffset is { } offset)
            json["layout_offset"] = new JsonObject { ["x_mm"] = offset.X, ["y_mm"] = offset.Y };
        // Written only when false: the core applies its support edge rule when the member is absent.
        if (!supportEdgeRule)
            json["support_edge_rule"] = false;
        return json.ToJsonString();
    }

    // ---- internals ----

    // Reads the entry, lets `change` edit it, checks and normalises the result against the items of the editor, and stores it.
    // Nothing is stored when the normalised text equals the current one (the project stays as it is), when the entry cannot be read
    // (it is never overwritten) or when the check refuses it (the reason names the field).
    private static async Task<(SessionResult Result, string? Problem)> UpdateAsync(ProjectSession session, Action<JsonObject> change)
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
            KeepNextAnchoredId(root, AnchoredSetsOf(session));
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

    // The image record of images.<id> of an entry, or null when the entry holds none.
    private static JsonObject? ImageRecord(JsonObject root, uint image) =>
        root["images"] is JsonObject images ? images[Key(image)] as JsonObject : null;

    // The image record of images.<id> as the project holds it, or an empty object when it holds none.
    private static JsonObject ImageRecordOf(ProjectSession session, uint image) =>
        (ReadRoot(session) is JsonObject root ? ImageRecord(root, image) : null) ?? new JsonObject();

    // The image record of images.<id> for an update, created when the entry holds none.
    private static JsonObject ImageRecordOrNew(JsonObject root, uint image)
    {
        if (root["images"] is not JsonObject images)
        {
            images = new JsonObject();
            root["images"] = images;
        }
        string key = Key(image);
        if (images[key] is not JsonObject record)
        {
            record = new JsonObject();
            images[key] = record;
        }
        return record;
    }

    // Sets the members of the adjustments of an image. The keys of ADR 0025 are written. The threshold is only written while its step is on.
    private static void FillAdjustments(JsonObject members, ImageAdjustments a)
    {
        members["brightness"] = a.Brightness;
        members["contrast"] = a.Contrast;
        members["gamma"] = a.Gamma;
        members["blur"] = a.Blur;
        SetOrRemove(members, "threshold", a.Threshold is int threshold ? JsonValue.Create(threshold) : null);
        members["grayscale"] = a.Grayscale;
        members["invert"] = a.Invert;
        members["invert_mode"] = a.InvertMode;
    }

    private static ImageGeometry ReadGeometry(JsonObject geometry) => new ImageGeometry(
        Number(geometry, "rotation") ?? 0, Flag(geometry, "flip_horizontal") ?? false, Flag(geometry, "flip_vertical") ?? false);

    private static ImageAdjustments ReadAdjustments(JsonObject adjustments) => new ImageAdjustments(
        Number(adjustments, "brightness") ?? 0, Number(adjustments, "contrast") ?? 0, Number(adjustments, "gamma") ?? 1,
        Number(adjustments, "blur") ?? 0, (int?)Number(adjustments, "threshold"), Flag(adjustments, "grayscale") ?? false,
        Flag(adjustments, "invert") ?? false, Token(adjustments, "invert_mode") ?? "auto");

    // The anchored object of compute.json (anchored.<id>) of a set: its image, the placement, the maximum number of nails (max_nails),
    // the seed, the distances, the edge, density and mesh objects, and the motif with the object of each pattern. Every option is kept,
    // so a choice made back restores its values. An anchored mesh has no contours member: it always follows the contours.
    internal static JsonObject AnchoredSetObject(AnchoredSet set, AnchoredRules rules)
    {
        ComputeNailsParams fill = rules.Fill;
        var anchored = new JsonObject
        {
            ["image"] = set.Image,
            ["placement"] = fill.Placement,
            ["max_nails"] = fill.Count,
            ["seed"] = fill.Seed ?? throw new InvalidOperationException("An anchored fill needs a seed."),
            ["min_distance_mm"] = rules.MinDistanceMm,
            ["nail_diameter_mm"] = rules.NailDiameterMm,
            ["edge"] = EdgeObject(fill),
            ["density"] = DensityObject(fill),
            ["mesh"] = MeshObject(fill),
        };
        if (fill.Motif is { } motif)
            anchored["motif"] = CopyObject(motif);
        return anchored;
    }

    // The rules of an anchored set from its anchored object, or null when a required member is missing.
    internal static AnchoredRules? ReadAnchoredRules(JsonObject anchored)
    {
        string? placement = Token(anchored, "placement");
        int? maxNails = (int?)Number(anchored, "max_nails");
        string? seed = Token(anchored, "seed");
        double? minDistance = Number(anchored, "min_distance_mm");
        double? diameter = Number(anchored, "nail_diameter_mm");
        if (placement == null || maxNails == null || seed == null || minDistance == null || diameter == null)
            return null;
        ComputeNailsParams defaults = ComputeNailsParams.Default;
        JsonObject edge = Child(anchored, "edge");
        JsonObject density = Child(anchored, "density");
        JsonObject mesh = Child(anchored, "mesh");
        ComputeNailsParams fill = defaults with
        {
            Placement = placement,
            Count = maxNails.Value,
            Seed = seed,
            Detector = Token(edge, "detector") ?? defaults.Detector,
            LowThreshold = (int?)Number(edge, "low_threshold") ?? defaults.LowThreshold,
            HighThreshold = (int?)Number(edge, "high_threshold") ?? defaults.HighThreshold,
            BlackWhiteThreshold = (int?)Number(edge, "black_white_threshold"),
            DensityMethod = Token(density, "method") ?? defaults.DensityMethod,
            DensityPercent = Number(density, "percent") ?? defaults.DensityPercent,
            MeshMethod = Token(mesh, "method") ?? defaults.MeshMethod,
            GridSpacingMm = Number(mesh, "grid_spacing_mm") ?? defaults.GridSpacingMm,
            Contours = true,
            Motif = anchored["motif"] as JsonObject,
        };
        return new AnchoredRules(fill, minDistance.Value, diameter.Value);
    }

    // The anchored sets of an image whose placement differs between two compute.json texts (a type change), each with the placement
    // it had in `before`.
    private static IReadOnlyList<AnchoredReset> AnchoredResets(string before, string after, uint image)
    {
        Dictionary<uint, string> placements = AnchoredPlacementsOf(after, image);
        return AnchoredPlacementsOf(before, image)
            .Where(item => placements.TryGetValue(item.Key, out string? placement) && placement != item.Value)
            .Select(item => new AnchoredReset(item.Key, item.Value))
            .ToList();
    }

    // The placement of each anchored set of an image in a compute.json text, by set identifier.
    private static Dictionary<uint, string> AnchoredPlacementsOf(string text, uint image)
    {
        var placements = new Dictionary<uint, string>();
        if (JsonNode.Parse(text) is not JsonObject root || root["anchored"] is not JsonObject sets)
            return placements;
        foreach (KeyValuePair<string, JsonNode?> item in sets)
        {
            if (uint.TryParse(item.Key, NumberStyles.None, CultureInfo.InvariantCulture, out uint id) &&
                item.Value is JsonObject set && Id(set, "image") == image && Token(set, "placement") is string placement)
                placements[id] = placement;
        }
        return placements;
    }

    // The compute.json text with the type of an image set (loomora_jobs_set_image_type). A measuring call sizes the text, then the call
    // writes it. Refusal is the message when the text cannot be changed: the first error of the report, else the text of the code.
    private static unsafe (string? Text, string Refusal) ImageTypeText(string text, uint image, string type)
    {
        long needed = Native.JobsSetImageType(text, image, type, null, (nuint)0, out nint measured);
        List<SessionIssue> issues = ProjectBackend.TakeReport(measured);
        if (needed <= 0)
            return (null, Refusal(issues, (int)needed));
        byte[] bytes = new byte[needed];
        long written;
        nint writtenReport;
        fixed (byte* buffer = bytes)
            written = Native.JobsSetImageType(text, image, type, buffer, (nuint)bytes.Length, out writtenReport);
        ProjectBackend.TakeReport(writtenReport);
        if (written != needed)
            return (null, Refusal(issues, (int)written));
        return (Encoding.UTF8.GetString(bytes), string.Empty);
    }

    // Sets next_anchored_id of a compute.json object to max(saved, highest set identifier + 1), so that an identifier is never reused
    // and the saved value never decreases (ADR 0048, point 4).
    private static void KeepNextAnchoredId(JsonObject root, IReadOnlyList<AnchoredSet> sets)
    {
        ulong saved = Unsigned(root, "next_anchored_id") ?? 1;
        ulong above = sets.Select(set => (ulong)set.Id + 1).DefaultIfEmpty(1UL).Max();
        root["next_anchored_id"] = JsonValue.Create(Math.Max(saved, above));
    }

    // The anchored object of compute.json (anchored.<id> of each set), created when the entry holds none.
    private static JsonObject AnchoredObjectOrNew(JsonObject root)
    {
        if (root["anchored"] is not JsonObject sets)
        {
            sets = new JsonObject();
            root["anchored"] = sets;
        }
        return sets;
    }

    // The rules object of a set (anchored.<id> of a compute.json object), or null when it holds none.
    private static JsonObject? AnchoredSetObjectOf(JsonObject? root, uint set) =>
        root?["anchored"] is JsonObject sets ? sets[Key(set)] as JsonObject : null;

    // The anchored sets of the JSON array of loomora_editor_items_json (kind LOOMORA_KIND_ANCHORED). An entry that cannot be read is left out.
    private static IReadOnlyList<AnchoredSet> ParseAnchoredSets(string text)
    {
        var sets = new List<AnchoredSet>();
        if (JsonNode.Parse(text) is not JsonArray items)
            return sets;
        foreach (JsonNode? item in items)
        {
            if (item is JsonObject set && Id(set, "id") is uint id && Token(set, "name") is string name && Id(set, "image") is uint image)
                sets.Add(new AnchoredSet(id, name, image));
        }
        return sets;
    }

    // The anchored sets of the JSON array of loomora_project_anchored_json. An entry that cannot be read is left out.
    internal static IReadOnlyList<AnchoredSetEntry> ParseAnchoredListing(string text)
    {
        var sets = new List<AnchoredSetEntry>();
        if (JsonNode.Parse(text) is not JsonArray items)
            return sets;
        foreach (JsonNode? item in items)
        {
            if (item is JsonObject set && Id(set, "id") is uint id && Token(set, "name") is string name && Id(set, "image") is uint image)
                sets.Add(new AnchoredSetEntry(id, name, image, Token(set, "placement")));
        }
        return sets;
    }

    private static string Refusal(IReadOnlyList<SessionIssue> issues, int code) =>
        issues.FirstOrDefault(issue => issue.IsError)?.Message ?? ProjectSession.CodeText(code);

    // Whether a fill is allowed on an image type by the native fill table (loomora_fill_check, spec 011 section G), with the reason when
    // it is not. Throws for a name the table does not know (a caller error).
    private static unsafe (bool Allowed, string Reason) FillAllowed(string imageType, string fill)
    {
        byte[] buffer = new byte[ReasonCapacity];
        int result;
        fixed (byte* reason = buffer)
            result = Native.FillCheck(imageType, fill, reason, (nuint)buffer.Length);
        int end = Array.IndexOf(buffer, (byte)0);
        string text = Encoding.UTF8.GetString(buffer, 0, end < 0 ? buffer.Length : end);
        return result switch
        {
            1 => (true, string.Empty),
            0 => (false, text),
            _ => throw new ArgumentException($"loomora_fill_check refused the names \"{imageType}\" and \"{fill}\".", nameof(fill)),
        };
    }

    private static NailSources EmptySources() =>
        new NailSources(new Dictionary<uint, ImageSource>());

    // The nail sources of the JSON of loomora_jobs_nail_sources (contracts/c-api.md section 3).
    private static NailSources ParseNailSources(string text)
    {
        var images = new Dictionary<uint, ImageSource>();
        if (JsonNode.Parse(text) is not JsonObject root)
            return new NailSources(images);
        if (root["images"] is JsonObject imageObjects)
        {
            foreach (KeyValuePair<string, JsonNode?> item in imageObjects)
            {
                if (uint.TryParse(item.Key, NumberStyles.None, CultureInfo.InvariantCulture, out uint id) &&
                    item.Value is JsonObject source)
                    images[id] = new ImageSource(Flag(source, "anchored") ?? false, BlockedBy(source),
                                                 AnchoredSetSources(source["sets"]));
            }
        }
        return new NailSources(images);
    }

    // The anchored sets of an image entry: each {"id", "blocked_by"}, in the order of the array. An entry that cannot be read is left out.
    private static IReadOnlyList<AnchoredSetSource> AnchoredSetSources(JsonNode? node)
    {
        var list = new List<AnchoredSetSource>();
        if (node is not JsonArray array)
            return list;
        foreach (JsonNode? item in array)
        {
            if (item is JsonObject set && Id(set, "id") is uint id)
                list.Add(new AnchoredSetSource(id, BlockedBy(set)));
        }
        return list;
    }

    // The Strings named in the blocked_by list of a frame, an image or a set entry.
    private static IReadOnlyList<(uint Id, string Name)> BlockedBy(JsonObject source)
    {
        var list = new List<(uint Id, string Name)>();
        if (source["blocked_by"] is not JsonArray array)
            return list;
        foreach (JsonNode? item in array)
        {
            if (item is JsonObject use && Id(use, "string") is uint id && Token(use, "name") is string name)
                list.Add((id, name));
        }
        return list;
    }

    private static string Key(uint id) => id.ToString(CultureInfo.InvariantCulture);

    private static string? Token(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    // A node read from text converts to any number type. A node set in memory gives the type it was set from only, so a whole
    // number is read as an int too.
    private static double? Number(JsonObject obj, string member)
    {
        if (obj[member] is not JsonValue value)
            return null;
        if (value.TryGetValue(out double number))
            return number;
        return value.TryGetValue(out int whole) ? whole : null;
    }

    private static uint? Id(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out uint id) ? id : null;

    private static bool? Flag(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out bool flag) ? flag : null;

    // The object a member holds, or an empty one when it holds none (or holds something else).
    private static JsonObject Child(JsonObject obj, string member) => obj[member] as JsonObject ?? new JsonObject();

    // The ids of a JSON array (the spools of a String). Null when the node is absent or is not an array.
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

    private static JsonArray IdArray(IEnumerable<uint> ids)
    {
        var array = new JsonArray();
        foreach (uint id in ids)
            array.Add(JsonValue.Create(id));
        return array;
    }

    // An unsigned 64-bit integer member (next_string_id), or null when it is absent or not one.
    private static ulong? Unsigned(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out ulong number) ? number : null;

    // Sets the member to `value`, or removes it when `value` is null (nothing is chosen for it).
    private static void SetOrRemove(JsonObject obj, string member, JsonNode? value)
    {
        if (value == null)
            obj.Remove(member);
        else
            obj[member] = value;
    }
}
