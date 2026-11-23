// The lossy double of the UI battery (spec 004, T100, FR-043, SC-009). Only the test-double build contains this
// file's code (#if LOOMORA_UI_TEST_DOUBLE, set by the MSBuild property LoomoraUiTestDouble=true, see the project
// file and `python tools/build.py windows modern` with its flag ui-test-double): the default and published builds
// hold neither this class nor the option string for it, which tools/check_ui_double.py verifies.
//
// `--ui-test <scenario> --lossy <kind.field>` makes ProjectSession drop one field on every save: just before the
// editor is saved, the field is removed from every item of its kind (or, when the backend refuses an item without
// it, set to an empty or another value), so the file on disk has lost it while the controls and the session still
// show it. A project that has no such item, or no such member, has nothing to lose and is saved as it is. The
// scenario `roundtrip-matrix` must then fail and name the field; the scenario `lossy-double` (run by
// tools/run_ui_tests.py) asserts that for every field it lists.
//
// The field names are those of tools/gen_field_matrix.py (`kind.path`, `*` for every member of an object):
//   manifest.title                          the title of the project
//   frame.<path>, layout.<path>, image.<path>, spool.<path>
//                                           a member of the JSON of every item of that kind
//   jobs.<path>                             a member of the JSON text of the entry x-loomora/jobs.json
#if LOOMORA_UI_TEST_DOUBLE
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.UiTest;

internal static unsafe class LossyDouble
{
    internal const string Option = "--lossy";

    // The result line a save prints when the double could not lose its field (a FAIL line carrying this marker):
    // tools/run_ui_tests.py counts it as a failure of the double, never as the loss it was asked for.
    internal const string ErrorMarker = "LOSSY-DOUBLE-ERROR";

    private const string JobsEntryName = "x-loomora/jobs.json";

    private static readonly JsonSerializerOptions Options = new JsonSerializerOptions
    {
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    // The field to drop (`kind.path`), or null when the option was not given.
    internal static string? Field { get; set; }

    // True when the field names a kind and a member this double knows how to drop.
    internal static bool IsKnown(string field) => KindOf(field, out _, out _) != Target.None;

    private enum Target { None, Title, Items, Jobs }

    // The ways to lose a member, in the order they are tried: removed, emptied, replaced by another value.
    private enum Loss { Remove, Empty, Other }

    // Values of a text member that a closed list allows (the outline type of a frame, a colour mode, ...): tried
    // one after the other when the text with a suffix is refused.
    private static readonly string[] Alternatives =
        { "rectangle", "polygon", "circle", "ellipse", "heart", "star", "svg", "gray", "color", "bw" };

    private static IEnumerable<(Loss Loss, int Alternative)> Attempts()
    {
        yield return (Loss.Remove, 0);
        yield return (Loss.Empty, 0);
        for (int alternative = 0; alternative <= Alternatives.Length; alternative++)
            yield return (Loss.Other, alternative);
    }

    private static Target KindOf(string field, out int kind, out string[] path)
    {
        kind = 0;
        path = Array.Empty<string>();
        int dot = field.IndexOf('.');
        if (dot <= 0 || dot == field.Length - 1)
            return Target.None;
        string name = field.Substring(0, dot);
        path = field.Substring(dot + 1).Split('.');
        switch (name)
        {
            case "manifest":
                return field == "manifest.title" ? Target.Title : Target.None;
            case "jobs":
                return Target.Jobs;
            case "frame":
                kind = Native.KindFrame;
                return Target.Items;
            case "layout":
                kind = Native.KindLayout;
                return Target.Items;
            case "image":
                kind = Native.KindImage;
                return Target.Items;
            case "spool":
                kind = Native.KindSpool;
                return Target.Items;
            default:
                return Target.None;
        }
    }

    // Drops the field from the editor of `session`; null when it was dropped or when the project has nothing to
    // lose (no field to drop, no such item or member), else why it could not be (the save is then refused with that
    // reason and a FAIL line carries it, so that a double that cannot lose its field never passes for a lossy one).
    internal static string? Apply(ProjectSession session, nint editor)
    {
        string? field = Field;
        if (field == null)
            return null;
        string? problem;
        Target target = KindOf(field, out int kind, out string[] path);
        switch (target)
        {
            case Target.Title:
                problem = Native.EditorSetTitle(editor, string.Empty) == 0 ? null : "the title was refused";
                break;
            case Target.Items:
                problem = DropFromItems(editor, kind, path, field);
                break;
            case Target.Jobs:
                problem = DropFromJobs(session, editor, path, field);
                break;
            default:
                problem = "unknown field " + field;
                break;
        }
        if (problem != null)
            Probe.WriteToStandardOutput("FAIL " + UiTestOptions.ScenarioName + "/lossy-double " + ErrorMarker + " " +
                                        field + ": " + problem + '\n', new UTF8Encoding(false));
        return problem;
    }

    private static string? DropFromItems(nint editor, int kind, string[] path, string field)
    {
        long needed = Native.EditorItemsJson(editor, kind, null, 0);
        if (needed < 0)
            return "cannot read the items of " + field;
        var bytes = new byte[needed];
        fixed (byte* pointer = bytes.Length > 0 ? bytes : new byte[1])
            if (Native.EditorItemsJson(editor, kind, pointer, (nuint)bytes.Length) != needed)
                return "cannot read the items of " + field;
        if (!(JsonNode.Parse(bytes) is JsonArray items))
            return "the items of " + field + " are not a list";
        int candidates = 0;
        int dropped = 0;
        var refusals = new List<string>();
        foreach (JsonNode? node in items)
        {
            if (!(node is JsonObject item) || !(item["id"] is JsonValue idValue) || !idValue.TryGetValue(out uint id))
                continue;
            item.Remove("id");
            bool reached = false;
            string before = item.ToJsonString(Options);
            foreach ((Loss loss, int alternative) in Attempts())
            {
                var copy = (JsonObject)item.DeepClone();
                if (Lose(copy, path, 0, loss, alternative) == 0)
                    break; // the member is not in this item: nothing to lose
                reached = true;
                string after = copy.ToJsonString(Options);
                if (after == before)
                    continue; // this attempt leaves the member as it is: not a loss
                int rc = Native.EditorReplaceItem(editor, kind, id, after, 1);
                if (rc == 0)
                {
                    dropped++;
                    break;
                }
                if (refusals.Count < 8)
                    refusals.Add("item " + id.ToString(CultureInfo.InvariantCulture) + " " + loss + " " +
                                 alternative.ToString(CultureInfo.InvariantCulture) + " refused with " +
                                 rc.ToString(CultureInfo.InvariantCulture));
            }
            if (reached)
                candidates++;
        }
        if (candidates == 0 || dropped > 0)
            return null; // nothing to lose, or lost from at least one item (the backend keeps some, such as a 3D frame, as they are)
        return "the backend refused to let " + field + " be lost: " + string.Join(", ", refusals);
    }

    private static string? DropFromJobs(ProjectSession session, nint editor, string[] path, string field)
    {
        byte[]? text = session.ReadEntry(JobsEntryName);
        if (text == null)
            return null; // no compute parameters in this project: nothing to lose
        if (!(JsonNode.Parse(text) is JsonObject root))
            return JobsEntryName + " is not a JSON object";
        if (Lose(root, path, 0, Loss.Remove, 0) == 0)
            return null;
        byte[] bytes = Encoding.UTF8.GetBytes(root.ToJsonString(Options));
        fixed (byte* pointer = bytes)
            return Native.EditorSetExtension(editor, JobsEntryName, pointer, (nuint)bytes.Length) == 0
                ? null
                : "the backend refused " + JobsEntryName + " without " + field;
    }

    // Removes, empties or changes the member at `path` below `node`, in every object a `*` reaches; returns how
    // many members were reached.
    private static int Lose(JsonObject node, string[] path, int index, Loss loss, int alternative)
    {
        string name = path[index];
        var members = new List<string>();
        if (name == "*")
        {
            foreach (KeyValuePair<string, JsonNode?> pair in node)
                members.Add(pair.Key);
        }
        else if (node.ContainsKey(name))
        {
            members.Add(name);
        }
        int reached = 0;
        foreach (string member in members)
        {
            if (index + 1 < path.Length)
            {
                if (node[member] is JsonObject child)
                    reached += Lose(child, path, index + 1, loss, alternative);
                continue;
            }
            reached++;
            if (loss == Loss.Remove)
                node.Remove(member);
            else
                node[member] = Changed(node[member], loss, alternative);
        }
        return reached;
    }

    // The member as it is after the loss: empty (text "", list [], object {}, number 0, flag false) or another
    // value of the same type.
    private static JsonNode? Changed(JsonNode? value, Loss loss, int alternative)
    {
        if (value is JsonValue scalar)
        {
            if (scalar.TryGetValue(out string? text))
                return loss == Loss.Empty ? string.Empty : alternative == 0 ? text + "x" : Alternatives[alternative - 1];
            if (scalar.TryGetValue(out bool flag))
                return !flag;
            if (scalar.TryGetValue(out double number))
                return loss == Loss.Empty ? 0 : (number > 2 ? number / 2 : number + 1);
        }
        if (value is JsonArray)
            return new JsonArray();
        if (value is JsonObject)
            return new JsonObject();
        return null;
    }
}
#endif
