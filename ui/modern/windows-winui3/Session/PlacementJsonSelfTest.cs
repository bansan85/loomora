// The checks of the placement request JSON (JobsEntry.PlacementJson) that need no project: the member support_edge_rule is written
// only when the flag is false, so a request built without it keeps the JSON it had, and the request of an anchored nails preview
// holds the member false. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

internal static class PlacementJsonSelfTest
{
    // A fixed seed: the placement JSON needs one, and the checks must not draw a random one.
    private const string TestSeed = "0123456789abcdef";

    internal static void Run(List<string> failures)
    {
        ComputeNailsParams parameters = ComputeNailsParams.Default with { Seed = TestSeed };
        var layout = new LayoutParams(10, 1.2, Stored: true);
        string absent = JobsEntry.PlacementJson(parameters, layout, hasImage: false);
        string enabled = JobsEntry.PlacementJson(parameters, layout, hasImage: false, supportEdgeRule: true);
        string disabled = JobsEntry.PlacementJson(parameters, layout, hasImage: false, supportEdgeRule: false);

        Expect(failures, JsonNode.Parse(absent)!["support_edge_rule"] == null,
            "a placement request built without the flag must hold no support_edge_rule member");
        Expect(failures, enabled == absent,
            "a placement request built with the flag true must be the request built without it");
        Expect(failures, JsonNode.Parse(disabled)!["support_edge_rule"]?.GetValue<bool>() == false,
            "a placement request built with the flag false must hold support_edge_rule false");
        var withoutMember = (JsonObject)JsonNode.Parse(disabled)!;
        withoutMember.Remove("support_edge_rule");
        Expect(failures, withoutMember.ToJsonString() == absent,
            "a placement request built with the flag false must differ from the one built without it by that member only");

        string preview = JobsEntry.PlacementJson(parameters, layout, hasImage: true, layoutOffset: (0.0, 0.0),
                                                 imageType: "solid_shapes", supportEdgeRule: false);
        Expect(failures, JsonNode.Parse(preview)!["support_edge_rule"]?.GetValue<bool>() == false,
            "the placement request of an anchored nails preview must hold support_edge_rule false");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
