// The compute parameters of the project (ADR 0025, amended by ADR 0026): the extension entry x-loomora/jobs.json.
// It is read through the session (ProjectSession.ReadEntry: the entry the editor holds, else the one of the saved
// file) and written the one way every page writes it: the whole text is checked and normalised against the items of
// the editor (ProjectSession.CheckJobsAsync, loomora_jobs_validate), then stored (ProjectSession.SetEntryAsync,
// loomora_editor_set_extension), so that the Images, Nail layouts, Spools, Network and Compute pages all start
// from what the others stored. A member this class does not edit is kept as it is. This file handles
// compute_path (the Compute path page and the weaving strategy of the Spools page), compute_nails (the Compute nails
// page) and network.mode (the Network page).
// Source: docs/implementation/adr/0025-compute-parameters-extension-entry.md and 0026-compute-parameters-amendment.md,
// tasks.md T065, T086, T087.
using System;
using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

// The members of compute_path (ADR 0026, point 1). `nail_count` is not one of them: the number of nails is the chosen
// layout's. StartNail is null for the first nail of the layout chosen on the page.
internal sealed record ComputePathParams(
    string Mode, string Algorithm, string FillPattern, double MaxLengthM, double ErrorThresholdPct, uint? StartNail,
    int LineCount, double Transparency, double StringDiameterMm, double Contrast, string Resolution, string Engine,
    string Strategy)
{
    // The values of a project that never saved the Compute path page (the defaults of the page).
    public static ComputePathParams Default { get; } = new ComputePathParams(
        JobsEntry.ModePhoto, JobsEntry.Greedy, JobsEntry.NoFillPattern, 300, 1, null, 3000, 1, 0.3, 0,
        JobsEntry.StandardResolution, JobsEntry.AutoEngine, JobsEntry.Sequential);
}

// The members of compute_nails: the ids of the support, the nail layout and the image, the placement and the
// parameters of that placement (the other two parameter objects are not stored, ADR 0025 decision 6), the target
// zones and the name of the computed nails (ADR 0028, point 1). Frame, Layout and Image are not read from Default
// (the page takes the first item when nothing is stored).
internal sealed record ComputeNailsParams(
    uint Frame, uint Layout, uint Image, string Placement, string Detector, int LowThreshold, int HighThreshold,
    string DensityMethod, double DensityPercent, string MeshMethod, double GridSpacingMm,
    bool Outer, bool Exclusions, bool Interior, string ComputedName)
{
    // The values of a project that holds no compute_nails object (the defaults of the page, ADR 0028, point 1).
    public static ComputeNailsParams Default { get; } = new ComputeNailsParams(
        0, 0, 0, JobsEntry.PlacementOutline, "canny", 50, 150, "blue_noise", 50, "adaptive_grid", 10,
        true, false, false, "Computed nails");
}

internal static class JobsEntry
{
    // The entry of the project and the closed token lists the pages use.
    internal const string EntryName = "x-loomora/jobs.json";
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
        ComputePathParams defaults = ComputePathParams.Default;
        if (ReadRoot(session)?["compute_path"] is not JsonObject path)
            return (defaults, false);
        string mode = Token(path, "mode") ?? defaults.Mode;
        string? algorithm = Token(path, "algorithm");
        if (algorithm == null && (mode == Greedy || mode == LeastSquares || mode == Metaheuristic))
        {
            // A project saved before ADR 0026 holds the algorithm in `mode`.
            algorithm = mode;
            mode = ModePhoto;
        }
        uint? start = path["start_nail"] is JsonValue value && value.TryGetValue(out uint nail) ? nail : null;
        return (new ComputePathParams(
            mode, algorithm ?? defaults.Algorithm, Token(path, "fill_pattern") ?? defaults.FillPattern,
            Number(path, "max_length_m") ?? defaults.MaxLengthM,
            Number(path, "error_threshold_pct") ?? defaults.ErrorThresholdPct, start,
            (int?)Number(path, "line_count") ?? defaults.LineCount, Number(path, "transparency") ?? defaults.Transparency,
            Number(path, "string_diameter_mm") ?? defaults.StringDiameterMm, Number(path, "contrast") ?? defaults.Contrast,
            Token(path, "resolution") ?? defaults.Resolution, Token(path, "engine") ?? defaults.Engine,
            Token(path, "strategy") ?? defaults.Strategy), true);
    }

    // Saves every member of compute_path from `parameters`; the members of the object this class does not know are kept.
    public static Task<(SessionResult Result, string? Problem)> SetComputePathAsync(ProjectSession session,
                                                                                     ComputePathParams parameters) =>
        UpdateAsync(session, root =>
        {
            JsonObject path = root["compute_path"] as JsonObject ?? new JsonObject();
            Fill(path, parameters, onlyMissing: false);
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
            JsonObject path = root["compute_path"] as JsonObject ?? new JsonObject();
            Migrate(path);
            Fill(path, ComputePathParams.Default, onlyMissing: true);
            path["strategy"] = strategy;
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
            Id(nails, "image") is not uint image || Token(nails, "placement") is not string placement)
            return null;
        JsonObject edge = nails["edge"] as JsonObject ?? new JsonObject();
        JsonObject density = nails["density"] as JsonObject ?? new JsonObject();
        JsonObject mesh = nails["mesh"] as JsonObject ?? new JsonObject();
        JsonObject targets = nails["targets"] as JsonObject ?? new JsonObject();
        ComputeNailsParams defaults = ComputeNailsParams.Default;
        return new ComputeNailsParams(frame, layout, image, placement,
            Token(edge, "detector") ?? "canny", (int?)Number(edge, "low_threshold") ?? 50,
            (int?)Number(edge, "high_threshold") ?? 150, Token(density, "method") ?? "blue_noise",
            Number(density, "percent") ?? 50, Token(mesh, "method") ?? "adaptive_grid",
            Number(mesh, "grid_spacing_mm") ?? 10,
            Flag(targets, "outer") ?? defaults.Outer, Flag(targets, "exclusions") ?? defaults.Exclusions,
            Flag(targets, "interior") ?? defaults.Interior, Token(nails, "computed_name") ?? defaults.ComputedName);
    }

    // Saves compute_nails: the three ids, the placement, and the one parameter object the placement needs (the
    // others are removed: what is stored is what is used). The members this class does not know are kept.
    public static Task<(SessionResult Result, string? Problem)> SetComputeNailsAsync(ProjectSession session,
                                                                                       ComputeNailsParams parameters) =>
        UpdateAsync(session, root =>
        {
            JsonObject nails = root["compute_nails"] as JsonObject ?? new JsonObject();
            nails["frame"] = parameters.Frame;
            nails["layout"] = parameters.Layout;
            nails["image"] = parameters.Image;
            nails["placement"] = parameters.Placement;
            nails["targets"] = new JsonObject
            {
                ["outer"] = parameters.Outer,
                ["exclusions"] = parameters.Exclusions,
                ["interior"] = parameters.Interior,
            };
            nails["computed_name"] = parameters.ComputedName;
            nails.Remove("edge");
            nails.Remove("density");
            nails.Remove("mesh");
            switch (parameters.Placement)
            {
                case PlacementEdge:
                    nails["edge"] = new JsonObject
                    {
                        ["detector"] = parameters.Detector,
                        ["low_threshold"] = parameters.LowThreshold,
                        ["high_threshold"] = parameters.HighThreshold,
                    };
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
                    };
                    break;
            }
            root["version"] = 1;
            root["compute_nails"] = nails;
        });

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
            JobsCheck check = await session.CheckJobsAsync(root.ToJsonString());
            if (!check.Succeeded || check.Normalised == null)
                return (SessionResult.Fail(Native.ErrInvalidItem, check.Message, Unchanged), check.Message);
            if (current != null && Encoding.UTF8.GetString(check.Normalised) == current)
                return (SessionResult.Ok(), null);
            return (await session.SetEntryAsync(EntryName, check.Normalised), null);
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

    // A project saved before ADR 0026 holds the algorithm in `mode`: the member moves to `algorithm`, and `mode`
    // takes the drawing mode "photo" (the default).
    private static void Migrate(JsonObject path)
    {
        if (path.ContainsKey("algorithm") || Token(path, "mode") is not string mode ||
            (mode != Greedy && mode != LeastSquares && mode != Metaheuristic))
            return;
        path["algorithm"] = mode;
        path["mode"] = ModePhoto;
    }

    // Sets the members of compute_path from `p`: all of them, or only the ones the object does not hold.
    private static void Fill(JsonObject path, ComputePathParams p, bool onlyMissing)
    {
        void Set(string member, JsonNode? value)
        {
            if (!onlyMissing || !path.ContainsKey(member))
                path[member] = value;
        }

        Set("mode", p.Mode);
        Set("algorithm", p.Algorithm);
        Set("fill_pattern", p.FillPattern);
        Set("max_length_m", p.MaxLengthM);
        Set("error_threshold_pct", p.ErrorThresholdPct);
        Set("start_nail", p.StartNail.HasValue ? JsonValue.Create(p.StartNail.Value) : null);
        Set("line_count", p.LineCount);
        Set("transparency", p.Transparency);
        Set("string_diameter_mm", p.StringDiameterMm);
        Set("contrast", p.Contrast);
        Set("resolution", p.Resolution);
        Set("engine", p.Engine);
        Set("strategy", p.Strategy);
    }

    private static string? Token(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    private static double? Number(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out double number) ? number : null;

    private static uint? Id(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out uint id) ? id : null;

    private static bool? Flag(JsonObject obj, string member) =>
        obj[member] is JsonValue value && value.TryGetValue(out bool flag) ? flag : null;
}
