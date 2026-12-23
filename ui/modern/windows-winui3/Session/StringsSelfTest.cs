// The checks of the String data layer that need no UI: the request of a String, its round trip through compute.json, and, on
// a project built in memory (a spool, a support and an image), the save and read of a String, the anchored rules of an image,
// the defaults of a String and the reset of a fill when the image type changes. Called by Settings.SelfTest. Each failing check
// is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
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
        // The project checks await the core. They run on a worker thread, so that no UI context waits for them.
        Task.Run(() => CheckProjectAsync(failures)).GetAwaiter().GetResult();
    }

    // The request names the String and carries its compute members, and none of the items the String holds.
    private static void CheckRequest(List<string> failures)
    {
        JsonObject? request = JsonNode.Parse(JobsEntry.RequestFor(SampleString(3, 5))) as JsonObject;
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
        foreach (string member in new[] { "composition", "frame", "layout", "image" })
            Expect(failures, !request.ContainsKey(member), "the request must not carry " + member);
    }

    // A String written into compute.json reads back as it was written, with a layout and without one, with a result name and without.
    private static void CheckRoundTrip(List<string> failures)
    {
        StringParams fixedNails = SampleString(3, 5);
        StringParams anchored = SampleString(4, null) with { Name = "Portrait", ResultName = string.Empty };
        var root = new JsonObject { ["version"] = 1 };
        JobsEntry.SetString(root, fixedNails);
        JobsEntry.SetString(root, anchored);
        JsonObject? stored = JsonNode.Parse(root.ToJsonString()) as JsonObject;
        IReadOnlyList<StringParams> read = stored == null ? Array.Empty<StringParams>() : JobsEntry.ReadStrings(stored);
        Expect(failures, read.Count == 2, "compute.json with two Strings must read back two Strings");
        Expect(failures, read.Any(s => s.Id == 3 && SameString(s, fixedNails)),
            "a String with fixed nails must read back as it was written");
        Expect(failures, read.Any(s => s.Id == 4 && SameString(s, anchored)),
            "a String with anchored nails must read back as it was written");
    }

    private static async Task CheckProjectAsync(List<string> failures)
    {
        Fixture? fixture = await CreateFixtureAsync(failures);
        if (fixture == null)
            return;
        try
        {
            await CheckSaveAndRead(failures, fixture);
            await CheckAnchoredRulesRemoved(failures, fixture);
            await CheckStringDefaults(failures, fixture);
            await CheckImageTypeReset(failures, fixture);
        }
        finally
        {
            fixture.Session.Dispose();
        }
    }

    // A String saved in the project reads back as it was saved, under the identifier the project gives it.
    private static async Task CheckSaveAndRead(List<string> failures, Fixture f)
    {
        StringParams draft = SampleString(0, null) with { Frame = f.Frame, Image = f.Image, Spools = new[] { f.Spool } };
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

    // Anchored rules are saved and read back, and null removes them from the image.
    private static async Task CheckAnchoredRulesRemoved(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Image, Rules("edge", 300));
        Expect(failures, set.Succeeded, "anchored rules must be saved: " + (problem ?? set.Reason));
        AnchoredRules? read = JobsEntry.AnchoredRulesOf(f.Session, f.Image);
        Expect(failures, read != null && read.Fill.Placement == "edge" && read.Fill.Count == 300,
            "anchored rules must read back with their placement and their maximum number of nails");

        (SessionResult removed, string? removeProblem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Image, null);
        Expect(failures, removed.Succeeded, "null must remove the anchored rules: " + (removeProblem ?? removed.Reason));
        Expect(failures, JobsEntry.AnchoredRulesOf(f.Session, f.Image) == null, "the anchored rules must be gone after null");
        Expect(failures, !ComputeText(f.Session).Contains("\"anchored\"", StringComparison.Ordinal),
            "the stored compute.json must hold no anchored member after null");
    }

    // The defaults of a String come from the core: the spool length in metres, and the length over the smaller side of an anchored
    // support (200 mm here). A String without a spool has neither.
    private static async Task CheckStringDefaults(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Image, Rules("edge", 300));
        Expect(failures, set.Succeeded, "anchored rules must be saved for the defaults: " + (problem ?? set.Reason));
        StringParams draft = SampleString(0, null) with { Frame = f.Frame, Image = f.Image, Spools = new[] { f.Spool } };
        (double? maxLength, int? lines) = JobsEntry.StringDefaultsOf(f.Session, draft);
        Expect(failures, maxLength == 1000, "the default maximum length must be the 1000 m of the spool");
        Expect(failures, lines == 5000, "the default line count must be the spool length over the 200 mm support, 5000 lines");
        (double? noLength, int? noLines) = JobsEntry.StringDefaultsOf(f.Session, draft with { Spools = Array.Empty<uint>() });
        Expect(failures, noLength == null && noLines == null, "a String without a spool must have no default length or line count");
    }

    // A change of the image type that forbids the anchored placement resets the fill to Edge with the Edge defaults of the core,
    // and reports the placement it reset from. A change that keeps the fill reports nothing.
    private static async Task CheckImageTypeReset(List<string> failures, Fixture f)
    {
        (SessionResult set, string? problem) = await JobsEntry.SetAnchoredRulesAsync(f.Session, f.Image, Rules("mesh", 300));
        Expect(failures, set.Succeeded, "a mesh fill must be saved on a solid shapes image: " + (problem ?? set.Reason));

        (SessionResult reset, string? refusal, string? resetFrom) = await JobsEntry.SetImageTypeAsync(f.Session, f.Image, Photograph);
        Expect(failures, reset.Succeeded, "the image type must change: " + (refusal ?? reset.Reason));
        Expect(failures, resetFrom == "mesh", "a change to photograph must report the mesh fill it reset");
        AnchoredRules? after = JobsEntry.AnchoredRulesOf(f.Session, f.Image);
        Expect(failures, after != null && after.Fill.Placement == "edge", "the reset fill must be Edge");
        JsonNode? edge = AnchoredMember(f.Session, f.Image, "edge");
        JsonNode? expected = JobsEntry.FillObject(ComputeNailsParams.Default with { Placement = "edge", Seed = AnchoredSeed })["edge"];
        Expect(failures, edge != null && expected != null && JsonNode.DeepEquals(edge, expected),
            "the Edge object of the reset must equal the Edge members of ComputeNailsParams.Default");

        (SessionResult back, string? backRefusal, string? noReset) = await JobsEntry.SetImageTypeAsync(f.Session, f.Image, SolidShapes);
        Expect(failures, back.Succeeded, "the image type must change back: " + (backRefusal ?? back.Reason));
        Expect(failures, noReset == null, "a change that keeps the fill must report no reset");
    }

    // A String of the vector mode, 900 lines and 60 m, with the layout given (null for anchored nails).
    private static StringParams SampleString(uint id, uint? layout) => new StringParams(
        id, "Bird outline", 2, layout, 2,
        new StringPlacement(80, new PlacementPoint(0.1, 0), new PlacementCrop(0, 0, 1, 1)),
        new uint[] { 1 },
        new ComputePathParams(JobsEntry.ModeVector, JobsEntry.Greedy, JobsEntry.NoFillPattern, 60, 1, null, 900,
                              JobsEntry.StandardResolution, JobsEntry.AutoEngine, JobsEntry.Sequential,
                              new HatchingParams(45, 5), new PolygonalParams(JobsEntry.SquaresShape, 10),
                              new LeastSquaresParams(0.1, false), new MetaheuristicParams(JobsEntry.GeneticVariant, 10000),
                              42, false),
        "Bird");

    // Anchored rules with the Edge defaults of the fill, a minimum distance of 2 mm and nails of 1 mm in diameter.
    private static AnchoredRules Rules(string placement, int maxNails) => new AnchoredRules(
        ComputeNailsParams.Default with { Placement = placement, Count = maxNails, Seed = AnchoredSeed }, 2, 1);

    private static bool SameString(StringParams a, StringParams b) =>
        a.Id == b.Id && a.Name == b.Name && a.Frame == b.Frame && a.Layout == b.Layout && a.Image == b.Image
        && a.Placement == b.Placement && a.Spools.SequenceEqual(b.Spools) && a.Compute == b.Compute
        && a.ResultName == b.ResultName;

    // A project built in memory: a spool of 1000 m, a circular support of 200 mm with no layout, and an image of the solid shapes type.
    private sealed record Fixture(ProjectSession Session, uint Spool, uint Frame, uint Image);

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
        return new Fixture(session, spool, support, image);
    }

    private static Fixture? Refused(List<string> failures, string what, string reason)
    {
        failures.Add("fixture: " + what + ": " + reason);
        return null;
    }

    // The text of compute.json as the project holds it.
    private static string ComputeText(ProjectSession session) =>
        Encoding.UTF8.GetString(session.ReadEntry(JobsEntry.EntryName) ?? Array.Empty<byte>());

    // A member of the anchored object of an image, as the stored compute.json holds it.
    private static JsonNode? AnchoredMember(ProjectSession session, uint image, string member)
    {
        var root = JsonNode.Parse(ComputeText(session)) as JsonObject;
        var images = root?["images"] as JsonObject;
        var record = images?[image.ToString(CultureInfo.InvariantCulture)] as JsonObject;
        var anchored = record?["anchored"] as JsonObject;
        return anchored?[member];
    }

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
