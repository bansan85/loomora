// The checks of the String data layer that need no UI: the request of a String, its round trip through compute.json, and, on
// a project built in memory (a spool, a support and an image with one anchored set), the save and read of a String, the items
// and the rules of the anchored sets, their nail sources, the reset of the fills when the image type changes, and the end of a
// run that is closed or saved. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Prototype.Pages;

namespace Loomora.WinUI.Session;

internal static class StringsSelfTest
{
    // A 32 by 32 pixel PNG, the source and the target of the image of the fixture: a crop must be at least 16 px of its image (jobs.cpp).
    private const string PngBase64 =
        "iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAAAAABWESUoAAAAF0lEQVR42mNg+E8hZBg1YdSEUROGqQkAIcT+EOjNkAAAAAAASUVORK5CYII=";
    // The seed of the anchored rules of the checks: 16 lowercase hexadecimal digits.
    private const string AnchoredSeed = "0123456789abcdef";
    private const string SolidShapes = "solid_shapes";
    private const string Photograph = "photograph";

    internal static void Run(List<string> failures)
    {
        CheckRequest(failures);
        CheckRoundTrip(failures);
        CheckStartNailOnlyWithFixedSet(failures);
        CheckAlgorithmObjectsKept(failures);
        CheckSetMotifFill(failures);
        CheckSetMotifPatterns(failures);
        // The project checks await the core. They run on a worker thread, so that no UI context waits for them.
        Task.Run(() => CheckProjectAsync(failures)).GetAwaiter().GetResult();
        Task.Run(() => CheckClosedSessionAsync(failures)).GetAwaiter().GetResult();
        CheckUiQueueClosed(failures);
    }

    // The request names the String and carries its compute members, and none of the items the String holds.
    private static void CheckRequest(List<string> failures)
    {
        JsonObject? request = JsonNode.Parse(JobsEntry.RequestText(null, SampleString(3, 5))) as JsonObject;
        if (request == null)
        {
            Expect(failures, false, "the request of a String must be a JSON object");
            return;
        }
        Expect(failures, request["string"]?.GetValue<uint>() == 3, "the request must name the String by its id");
        Expect(failures, request["mode"]?.GetValue<string>() == JobsEntry.ModeVector,
            "the request must carry the compute members of the String");
        Expect(failures, request["line_count"]?.GetValue<int>() == 900, "the request must carry the line count of the String");
        Expect(failures, request["result_name"]?.GetValue<string>() == "Bird", "the request must carry the result name of the String");
        foreach (string member in new[] { "composition", "frame", "layout", "anchored", "image" })
            Expect(failures, !request.ContainsKey(member), "the request must not carry " + member);
        Expect(failures, !request.ContainsKey("gpu_adapter"), "the request must leave the GPU adapter to the core");
        JsonNode? software = JsonNode.Parse(JobsEntry.RequestText(null, SampleString(3, 5), "software"));
        Expect(failures, software?["gpu_adapter"]?.GetValue<string>() == "software",
            "the request must name the GPU adapter it is given");
    }

    // A String written into compute.json reads back as it was written, with a layout, with an anchored set and with neither,
    // with a result name and without.
    private static void CheckRoundTrip(List<string> failures)
    {
        StringParams fixedNails = SampleString(3, 5);
        StringParams anchored = SampleString(4, null) with { Name = "Portrait", ResultName = string.Empty, Anchored = 2 };
        var root = new JsonObject { ["version"] = 1 };
        JobsEntry.SetString(root, fixedNails);
        JobsEntry.SetString(root, anchored);
        JsonObject? stored = JsonNode.Parse(root.ToJsonString()) as JsonObject;
        IReadOnlyList<StringParams> read = stored == null ? Array.Empty<StringParams>() : JobsEntry.ReadStrings(stored);
        Expect(failures, read.Count == 2, "compute.json with two Strings must read back two Strings");
        Expect(failures, read.Any(s => s.Id == 3 && SameString(s, fixedNails)),
            "a String with fixed nails must read back as it was written");
        Expect(failures, read.Any(s => s.Id == 4 && SameString(s, anchored)),
            "a String with an anchored set must read back as it was written");
    }

    // A String on an anchored set with a hatching motif is a vector run with hatching, and its hatching object mirrors the motif. The
    // fill the String stores is not used: the set decides it.
    private static void CheckSetMotifFill(List<string> failures)
    {
        JsonObject? compute = StringComputeOn("motif", JobsEntry.MotifObject(new MotifParams("hatching", 30, 7, JobsEntry.SquaresShape, 10)));
        Expect(failures, FillOf(compute) == "hatching", "a String on a hatching motif must fill with hatching");
        Expect(failures, compute?["hatching"]?["angle_deg"]?.GetValue<double>() == 30 && compute?["hatching"]?["step_mm"]?.GetValue<double>() == 7,
            "the hatching object of a String must mirror the angle and the step of the motif of its set");
        Expect(failures, compute?["polygonal_patterns"] == null, "a hatching String must hold no polygonal_patterns object");
        JsonObject fixedRoot = new JsonObject { ["version"] = 1 };
        JobsEntry.SetString(fixedRoot, SampleString(3, 5));
        Expect(failures, FillOf(StoredCompute(fixedRoot, 3)) == JobsEntry.NoFillPattern, "a String with fixed nails must be a photograph");
    }

    // Each motif gives its own fill: triangulation and polygonal patterns write their object with the motif's values, Eulerian path
    // writes none, and a set with no motif (edge) gives a photograph with no fill.
    private static void CheckSetMotifPatterns(List<string> failures)
    {
        JsonObject? triangles = StringComputeOn("motif", JobsEntry.MotifObject(new MotifParams("triangulation", 45, 8, JobsEntry.SquaresShape, 10)));
        Expect(failures, FillOf(triangles) == "triangulation" && triangles?["triangulation"]?["spacing_mm"]?.GetValue<double>() == 8
                         && triangles?["hatching"] == null && triangles?["polygonal_patterns"] == null,
            "a String on a triangulation motif must hold the triangulation object with the spacing of the motif, and no other pattern");
        JsonObject? polygons = StringComputeOn("motif", JobsEntry.MotifObject(new MotifParams("polygonal_patterns", 45, 10, "honeycomb", 12)));
        Expect(failures, FillOf(polygons) == "polygonal_patterns" && polygons?["polygonal_patterns"]?["shape"]?.GetValue<string>() == "honeycomb"
                         && polygons?["polygonal_patterns"]?["cell_size_mm"]?.GetValue<double>() == 12 && polygons?["hatching"] == null,
            "a String on a polygonal motif must hold the polygonal_patterns object of the motif, and no other pattern");
        JsonObject? eulerian = StringComputeOn("motif", JobsEntry.MotifObject(new MotifParams("eulerian_path", 45, 9, JobsEntry.SquaresShape, 10)));
        Expect(failures, FillOf(eulerian) == "eulerian_path" && NoPatternObject(eulerian),
            "a String on an Eulerian path motif must fill with eulerian_path and hold no pattern object");
        JsonObject? edges = StringComputeOn("edge", null);
        Expect(failures, FillOf(edges) == JobsEntry.NoFillPattern && NoPatternObject(edges),
            "a String on an anchored set with no motif must be a photograph with no fill and no pattern object");
    }

    // The compute object of a String on the anchored set 2 of the image 2, which has `placement` and the motif `motif` (or none).
    private static JsonObject? StringComputeOn(string placement, JsonObject? motif)
    {
        JsonObject root = RootWithSet(2, placement, motif);
        JobsEntry.SetString(root, SampleString(4, null) with { Anchored = 2 });
        return StoredCompute(root, 4);
    }

    // A compute.json object with the anchored set `set` of the image 2, with its placement and its motif object when it has one.
    private static JsonObject RootWithSet(uint set, string placement, JsonObject? motif)
    {
        var rules = new JsonObject
        {
            ["image"] = 2,
            ["placement"] = placement,
            ["max_nails"] = 300,
            ["seed"] = AnchoredSeed,
            ["min_distance_mm"] = 2,
            ["nail_diameter_mm"] = 1,
        };
        if (motif != null)
            rules["motif"] = motif;
        return new JsonObject
        {
            ["version"] = 1,
            ["anchored"] = new JsonObject { [set.ToString(CultureInfo.InvariantCulture)] = rules },
        };
    }

    // The compute object of the String `id` of a compute.json object, or null when it holds none.
    private static JsonObject? StoredCompute(JsonObject root, uint id) =>
        ((root["strings"] as JsonObject)?[id.ToString(CultureInfo.InvariantCulture)] as JsonObject)?["compute"] as JsonObject;

    private static string? FillOf(JsonObject? compute) => compute?["fill_pattern"]?.GetValue<string>();

    // True when a compute object holds none of the pattern objects.
    private static bool NoPatternObject(JsonObject? compute) =>
        compute != null && new[] { "hatching", "triangulation", "polygonal_patterns", "eulerian_path" }.All(name => compute[name] == null);

    private static async Task CheckProjectAsync(List<string> failures)
    {
        Fixture? fixture = await CreateFixtureAsync(failures);
        if (fixture == null)
            return;
        try
        {
            await CheckSaveAndRead(failures, fixture);
            CheckSetItems(failures, fixture);
            await CheckAnchoredRulesRemoved(failures, fixture);
            await CheckStringDefaults(failures, fixture);
            await CheckImageTypeReset(failures, fixture);
            await CheckSavedRunKeptAsync(failures, fixture);
            await CheckRunEndsWithCloseAsync(failures, fixture);
        }
        finally
        {
            fixture.Session.Dispose();
        }
    }

    // A String saved in the project reads back as it was saved, under the identifier the project gives it.
    private static async Task CheckSaveAndRead(List<string> failures, Fixture f)
    {
        StringParams draft = SampleString(0, null) with { Frame = f.Frame, Image = f.Image, Spools = new[] { f.Spool }, Anchored = f.Set.Id };
        (SessionResult result, string? problem, uint? id) = await JobsEntry.SaveStringAsync(f.Session, draft);
        if (!result.Succeeded || id is not uint saved)
        {
            Expect(failures, false, "a new String must be saved: " + (problem ?? result.Reason));
            return;
        }
        Expect(failures, saved == 1, "the first String of a project must take the identifier 1");
        StringParams? read = JobsEntry.Strings(f.Session).FirstOrDefault(s => s.Id == saved);
        Expect(failures, read != null && SameString(read, draft with { Id = saved }),
            "a saved String must read back as it was saved");
    }

    // The anchored sets of the project are the items of kind LOOMORA_KIND_ANCHORED, with their name and their image.
    private static void CheckSetItems(List<string> failures, Fixture f)
    {
        Expect(failures, JobsEntry.AnchoredSetsOf(f.Session).Contains(f.Set),
            "the anchored sets of the project must list the set with its name and its image");
    }

    // Anchored rules are saved and read back on their set, and null removes them.
    private static async Task CheckAnchoredRulesRemoved(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Set, Rules("edge", 300));
        Expect(failures, set.Succeeded, "anchored rules must be saved: " + (problem ?? set.Reason));
        AnchoredRules? read = JobsEntry.AnchoredRulesOf(f.Session, f.Set.Id);
        Expect(failures, read != null && read.Fill.Placement == "edge" && read.Fill.Count == 300,
            "anchored rules must read back with their placement and their maximum number of nails");
        Expect(failures, AnchoredObjectOf(f.Session, f.Set.Id)?["image"]?.GetValue<uint>() == f.Image,
            "the anchored object of a set must name its image");
        Expect(failures, NextAnchoredId(f.Session) > f.Set.Id, "next_anchored_id must be above the identifier of the set");
        CheckNailSources(failures, f);

        (SessionResult removed, string? removeProblem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Set, null);
        Expect(failures, removed.Succeeded, "null must remove the anchored rules: " + (removeProblem ?? removed.Reason));
        Expect(failures, JobsEntry.AnchoredRulesOf(f.Session, f.Set.Id) == null, "the anchored rules must be gone after null");
        Expect(failures, AnchoredObjectOf(f.Session, f.Set.Id) == null,
            "the stored compute.json must hold no anchored object for the set after null");
    }

    // The nail source of the image lists its anchored sets. The core reads the sets from their rules, so the set holds rules here.
    private static void CheckNailSources(List<string> failures, Fixture f)
    {
        ImageSource? source = JobsEntry.NailSourcesOf(f.Session).Images.GetValueOrDefault(f.Image);
        Expect(failures, source?.Anchored == true, "an image with a set that holds rules must report anchored nails");
        Expect(failures, source?.Sets.Any(s => s.Id == f.Set.Id) == true, "the nail source of the image must list its set");
    }

    // The defaults of a String come from the core: the spool length in metres, and the length over the smaller side of an anchored
    // support (200 mm here). A String without a spool has neither.
    private static async Task CheckStringDefaults(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Set, Rules("edge", 300));
        Expect(failures, set.Succeeded, "anchored rules must be saved for the defaults: " + (problem ?? set.Reason));
        StringParams draft = SampleString(0, null) with { Frame = f.Frame, Image = f.Image, Spools = new[] { f.Spool }, Anchored = f.Set.Id };
        (double? maxLength, int? lines) = JobsEntry.StringDefaultsOf(f.Session, draft);
        Expect(failures, maxLength == 1000, "the default maximum length must be the 1000 m of the spool");
        Expect(failures, lines == 5000, "the default line count must be the spool length over the 200 mm support, 5000 lines");
        (double? noLength, int? noLines) = JobsEntry.StringDefaultsOf(f.Session, draft with { Spools = Array.Empty<uint>() });
        Expect(failures, noLength == null && noLines == null, "a String without a spool must have no default length or line count");
    }

    // A change of the image type that forbids the mesh placement resets the fill of each set of the image to Edge with the Edge
    // defaults of the core, and reports the placement each set reset from. A change that keeps the fills reports nothing.
    private static async Task CheckImageTypeReset(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Set, Rules("mesh", 300));
        Expect(failures, set.Succeeded, "a mesh fill must be saved on a solid shapes image: " + (problem ?? set.Reason));
        (SessionResult added, AnchoredSet border) = await AddSetAsync(f.Session, f.Image, "Border");
        Expect(failures, added.Succeeded, "a second anchored set must be added: " + added.Reason);
        (SessionResult borderSet, string? borderProblem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, border, Rules("mesh", 200));
        Expect(failures, borderSet.Succeeded, "a mesh fill must be saved on the second set: " + (borderProblem ?? borderSet.Reason));

        (SessionResult reset, string? refusal, IReadOnlyList<AnchoredReset> resets) =
            await JobsEntry.SetImageTypeAsync(f.Session, f.Image, Photograph);
        Expect(failures, reset.Succeeded, "the image type must change: " + (refusal ?? reset.Reason));
        Expect(failures, resets.Count == 2 && resets.Contains(new AnchoredReset(f.Set.Id, "mesh"))
                         && resets.Contains(new AnchoredReset(border.Id, "mesh")),
            "a change to photograph must report the mesh fill of each set it reset");
        AnchoredRules? after = JobsEntry.AnchoredRulesOf(f.Session, f.Set.Id);
        Expect(failures, after != null && after.Fill.Placement == "edge", "the reset fill must be Edge");
        Expect(failures, JobsEntry.AnchoredRulesOf(f.Session, border.Id)?.Fill.Placement == "edge", "the second set must reset to Edge too");
        JsonNode? edge = AnchoredMember(f.Session, f.Set.Id, "edge");
        JsonNode? expected = JobsEntry.FillObject(ComputeNailsParams.Default with { Placement = "edge", Seed = AnchoredSeed })["edge"];
        Expect(failures, edge != null && expected != null && JsonNode.DeepEquals(edge, expected),
            "the Edge object of the reset must equal the Edge members of ComputeNailsParams.Default");

        (SessionResult back, string? backRefusal, IReadOnlyList<AnchoredReset> noReset) =
            await JobsEntry.SetImageTypeAsync(f.Session, f.Image, SolidShapes);
        Expect(failures, back.Succeeded, "the image type must change back: " + (backRefusal ?? back.Reason));
        Expect(failures, noReset.Count == 0, "a change that keeps the fills must report no reset");
    }

    // A finished run saved as a result keeps its job, marked as saved, so its strings stay drawn. A second save of that job is
    // refused, and a discard drops the job with its mark.
    private static async Task CheckSavedRunKeptAsync(List<string> failures, Fixture f)
    {
        PathComputationSession? run = await StartEdgeRunAsync(failures, f);
        if (run == null)
            return;
        await WaitForRunAsync(run);
        if (run.Phase != PathComputationSession.PhaseFinished || run.Lines == 0)
        {
            failures.Add("a run must finish with lines for the save check");
            run.Discard();
            return;
        }
        Expect(failures, !run.IsSaved, "a finished run must not be marked as saved before its save");
        SessionResult first = await run.SaveAsync(f.Session, "Saved run");
        Expect(failures, first.Succeeded && run.IsSaved && run.HasJob,
            "a finished run must save and keep its job, marked as saved: " + first.Reason);
        SessionResult second = await run.SaveAsync(f.Session, "Saved run");
        Expect(failures, !second.Succeeded && second.Reason == "The computation is already saved.",
            "a second save of a saved run must be refused");
        Expect(failures, run.IsSaved && run.HasJob, "a refused second save must keep the saved run");
        run.Discard();
        Expect(failures, !run.HasJob && !run.IsSaved, "discarding a saved run must drop its job and clear its mark");
    }

    // A run still going when its session closes is stopped and waited for: CloseAsync returns with the run over and its job
    // dropped.
    private static async Task CheckRunEndsWithCloseAsync(List<string> failures, Fixture f)
    {
        PathComputationSession? run = await StartEdgeRunAsync(failures, f);
        if (run == null)
            return;
        await run.CloseAsync();
        Expect(failures, !run.IsRunning && !run.HasJob, "a run closed with its session must end and drop its job");
    }

    // Starts a run of the fixture's String on the anchored set with edge rules, as CheckStringDefaults does. Null, with the reason
    // added to the failures, when the rules or the run are refused.
    private static async Task<PathComputationSession?> StartEdgeRunAsync(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Set, Rules("edge", 300));
        if (!set.Succeeded)
        {
            failures.Add("anchored rules must be saved for the run: " + (problem ?? set.Reason));
            return null;
        }
        StringParams s = SampleString(5, null) with { Frame = f.Frame, Image = f.Image, Spools = new[] { f.Spool }, Anchored = f.Set.Id };
        var run = new PathComputationSession();
        string? refusal = await run.StartAsync(f.Session, s);
        if (refusal != null)
        {
            failures.Add("a run must start: " + refusal);
            return null;
        }
        return run;
    }

    // Waits until the run is over. Its worker clears IsRunning once the run has ended, with the phase it ends in.
    private static async Task WaitForRunAsync(PathComputationSession run)
    {
        while (run.IsRunning)
            await Task.Delay(10);
    }

    // A session closed before a run starts starts no run: the refusal names the window as closing.
    private static async Task CheckClosedSessionAsync(List<string> failures)
    {
        var run = new PathComputationSession();
        await run.CloseAsync();
        using var project = new ProjectSession();
        string? refusal = await run.StartAsync(project, SampleString(3, 5));
        Expect(failures, refusal == PathComputationSession.ClosingRefusal, "a closed session must start no run");
    }

    // The UI queue of a run takes no work once its session is closed. A fake context counts the posted work.
    private static void CheckUiQueueClosed(List<string> failures)
    {
        var ui = new CountingContext();
        PathComputationSession.QueueUi(ui, closed: false, () => { });
        PathComputationSession.QueueUi(ui, closed: true, () => { });
        Expect(failures, ui.Posts == 1, "a closed session must queue no UI work");
        bool ranClosed = false;
        PathComputationSession.QueueUi(null, closed: true, () => ranClosed = true);
        Expect(failures, !ranClosed, "a closed session must run no UI work at once");
        bool ranOpen = false;
        PathComputationSession.QueueUi(null, closed: false, () => ranOpen = true);
        Expect(failures, ranOpen, "an open session without a UI context must run its work at once");
    }

    // A synchronization context that counts the posted work and runs none of it.
    private sealed class CountingContext : SynchronizationContext
    {
        internal int Posts { get; private set; }

        public override void Post(SendOrPostCallback d, object? state) => Posts++;
    }

    // A String of the vector mode, 900 lines and 60 m, with the layout given (null for anchored nails) and no anchored set.
    private static StringParams SampleString(uint id, uint? layout) => new StringParams(
        id, "Bird outline", 2, layout, null, 2,
        new StringPlacement(80, new PlacementPoint(0.1, 0), new PlacementCrop(0, 0, 1, 1)),
        new uint[] { 1 },
        new ComputePathParams(JobsEntry.ModeVector, JobsEntry.Greedy, 60, 1, null, 900,
                              JobsEntry.StandardResolution, JobsEntry.AutoEngine, JobsEntry.Sequential,
                              new LeastSquaresParams(0.1, false), new MetaheuristicParams(JobsEntry.GeneticVariant, 10000),
                              42, false),
        "Bird");

    // Anchored rules with the Edge defaults of the fill, a minimum distance of 2 mm and nails of 1 mm in diameter.
    private static AnchoredRules Rules(string placement, int maxNails) => new AnchoredRules(
        ComputeNailsParams.Default with { Placement = placement, Count = maxNails, Seed = AnchoredSeed }, 2, 1);

    // A start nail is written for a fixed nail set only: the core refuses one with an anchored set, so an anchored String writes none.
    private static void CheckStartNailOnlyWithFixedSet(List<string> failures)
    {
        StringParams fixedNails = WithStartNail(SampleString(3, 5), 4);
        StringParams anchored = WithStartNail(SampleString(4, null) with { Anchored = 2 }, 4);
        var root = new JsonObject { ["version"] = 1 };
        JobsEntry.SetString(root, fixedNails);
        JobsEntry.SetString(root, anchored);
        IReadOnlyList<StringParams> read = JobsEntry.ReadStrings(root);
        Expect(failures, read.Single(s => s.Id == 3).Compute.StartNail == 4, "a fixed nail set must store its start nail");
        Expect(failures, read.Single(s => s.Id == 4).Compute.StartNail == null, "an anchored set must store no start nail");
        Expect(failures, JsonNode.Parse(JobsEntry.RequestText(null, anchored))?["start_nail"] == null,
            "the request of an anchored set must carry no start nail");
    }

    // The least squares and metaheuristic objects are written and read back whichever algorithm is chosen, with the typed values.
    private static void CheckAlgorithmObjectsKept(List<string> failures)
    {
        var leastSquares = new LeastSquaresParams(0.7, true);
        var metaheuristic = new MetaheuristicParams("simulated_annealing", 4321);
        foreach (string algorithm in new[] { JobsEntry.Greedy, JobsEntry.LeastSquares, JobsEntry.Metaheuristic })
        {
            StringParams s = SampleString(3, 5);
            s = s with { Compute = s.Compute with { Algorithm = algorithm, LeastSquares = leastSquares, Metaheuristic = metaheuristic } };
            JsonObject? request = JsonNode.Parse(JobsEntry.RequestText(null, s)) as JsonObject;
            Expect(failures, request?["least_squares"]?["regularisation_lambda"]?.GetValue<double>() == 0.7
                && request?["least_squares"]?["non_negative"]?.GetValue<bool>() == true,
                "the least squares object must hold the typed values whichever algorithm is chosen: " + algorithm);
            Expect(failures, request?["metaheuristic"]?["variant"]?.GetValue<string>() == "simulated_annealing"
                && request?["metaheuristic"]?["iterations"]?.GetValue<int>() == 4321,
                "the metaheuristic object must hold the typed values whichever algorithm is chosen: " + algorithm);
            var root = new JsonObject { ["version"] = 1 };
            JobsEntry.SetString(root, s);
            ComputePathParams read = JobsEntry.ReadStrings(root).Single(item => item.Id == 3).Compute;
            Expect(failures, read.LeastSquares == leastSquares && read.Metaheuristic == metaheuristic,
                "the algorithm objects must read back as they were written, for algorithm " + algorithm);
        }
    }

    // The String with its start nail set to `start`.
    private static StringParams WithStartNail(StringParams s, uint? start) => s with { Compute = s.Compute with { StartNail = start } };

    private static bool SameString(StringParams a, StringParams b) =>
        a.Id == b.Id && a.Name == b.Name && a.Frame == b.Frame && a.Layout == b.Layout && a.Anchored == b.Anchored && a.Image == b.Image
        && a.Placement == b.Placement && a.Spools.SequenceEqual(b.Spools) && a.Compute == b.Compute
        && a.ResultName == b.ResultName;

    // A project built in memory: a spool of 1000 m, a circular support of 200 mm with no layout, an image of the solid shapes type
    // and one anchored set of that image.
    private sealed record Fixture(ProjectSession Session, uint Spool, uint Frame, uint Image, AnchoredSet Set);

    private static async Task<Fixture?> CreateFixtureAsync(List<string> failures)
    {
        var session = new ProjectSession();
        Fixture? fixture = await BuildFixtureAsync(session, failures);
        if (fixture == null)
            session.Dispose();
        return fixture;
    }

    private static async Task<Fixture?> BuildFixtureAsync(ProjectSession session, List<string> failures)
    {
        SessionResult created = session.New("String self-test");
        if (!created.Succeeded)
            return Refused(failures, "the project cannot be created", created.Reason);

        string spoolJson = SpoolItems.NewJson("Spool", "#000000", SpoolItems.NewOpacity, 0.1, 1000 * SpoolItems.MillimetresPerMetre);
        uint spool = 0;
        SessionResult spoolAdded = await session.EditAsync(editor => Native.EditorAddSpool(editor, spoolJson, out spool));
        if (!spoolAdded.Succeeded)
            return Refused(failures, "the spool cannot be added", spoolAdded.Reason);

        string frameParams = SupportStore.FrameParams("Support", SupportStore.DefaultBackground,
                                                      new ShapeSpec("Circle", 200, 200, new ShapeDetails()), null, new List<ZoneItem>());
        string? frame = SupportStore.FrameJson(frameParams, out string? problem);
        if (frame == null)
            return Refused(failures, "the support cannot be built", problem ?? "no reason is given");
        string frameJson = frame;
        uint support = 0;
        SessionResult supportAdded = await session.EditAsync(editor => SupportStore.Add(editor, frameJson, out support));
        if (!supportAdded.Succeeded)
            return Refused(failures, "the support cannot be added", supportAdded.Reason);

        string imageJson = new JsonObject
        {
            ["name"] = "Image", ["color_mode"] = "bw", ["shape"] = "square", ["width_px"] = 32, ["height_px"] = 32,
        }.ToJsonString();
        byte[] png = Convert.FromBase64String(PngBase64);
        uint image = 0;
        SessionResult imageAdded = await session.EditAsync(editor => AddImage(editor, imageJson, png, out image));
        if (!imageAdded.Succeeded)
            return Refused(failures, "the image cannot be added", imageAdded.Reason);

        string typeText = new JsonObject
        {
            ["version"] = 1,
            ["images"] = new JsonObject
            {
                [image.ToString(CultureInfo.InvariantCulture)] = new JsonObject
                {
                    ["adjustments"] = new JsonObject { ["type"] = SolidShapes },
                },
            },
        }.ToJsonString();
        JobsCheck check = await session.CheckJobsAsync(typeText);
        if (!check.Succeeded || check.Normalised == null)
            return Refused(failures, "the image type cannot be checked", check.Message);
        SessionResult typed = await session.SetComputeAsync(check.Normalised);
        if (!typed.Succeeded)
            return Refused(failures, "the image type cannot be stored", typed.Reason);

        (SessionResult setAdded, AnchoredSet set) = await AddSetAsync(session, image, "Outline");
        if (!setAdded.Succeeded)
            return Refused(failures, "the anchored set cannot be added", setAdded.Reason);
        return new Fixture(session, spool, support, image, set);
    }

    // Adds an anchored set named `name` to `image` through the editor (loomora_editor_add_anchored), as the Images page does.
    private static async Task<(SessionResult Result, AnchoredSet Set)> AddSetAsync(ProjectSession session, uint image, string name)
    {
        string json = new JsonObject { ["name"] = name }.ToJsonString();
        uint id = 0;
        SessionResult added = await session.EditAsync(editor => Native.EditorAddAnchored(editor, image, json, out id));
        return (added, new AnchoredSet(id, name, image));
    }

    private static Fixture? Refused(List<string> failures, string what, string reason)
    {
        failures.Add("fixture: " + what + ": " + reason);
        return null;
    }

    // The text of compute.json as the project holds it.
    private static string ComputeText(ProjectSession session) =>
        Encoding.UTF8.GetString(session.ReadEntry(JobsEntry.EntryName) ?? Array.Empty<byte>());

    // The anchored object of a set (anchored.<id> of compute.json), or null when the stored compute.json holds none.
    private static JsonObject? AnchoredObjectOf(ProjectSession session, uint set)
    {
        var root = JsonNode.Parse(ComputeText(session)) as JsonObject;
        var sets = root?["anchored"] as JsonObject;
        return sets?[set.ToString(CultureInfo.InvariantCulture)] as JsonObject;
    }

    // A member of the anchored object of a set, as the stored compute.json holds it.
    private static JsonNode? AnchoredMember(ProjectSession session, uint set, string member) => AnchoredObjectOf(session, set)?[member];

    // next_anchored_id of the stored compute.json, or null when it holds none.
    private static ulong? NextAnchoredId(ProjectSession session) =>
        (JsonNode.Parse(ComputeText(session)) as JsonObject)?["next_anchored_id"]?.GetValue<ulong>();

    private static unsafe int AddImage(nint editor, string json, byte[] png, out uint id)
    {
        fixed (byte* pixels = png)
            return Native.EditorAddImage(editor, json, pixels, (nuint)png.Length, pixels, (nuint)png.Length,
                                         pixels, (nuint)png.Length, out id);
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
