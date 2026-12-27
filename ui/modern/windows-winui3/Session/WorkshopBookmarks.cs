// The workshop bookmarks of a result: the steps the user kept, held in the project file as the member "bookmarks" of the
// result item. Store writes the whole list through loomora_editor_set_result_bookmarks. The rest is pure. The core refuses
// a step out of the result, a repeated step, and more than Max steps. Source: core/include/loomora_project.h.
using System;
using System.Collections.Generic;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

internal static class WorkshopBookmarks
{
    // The most bookmarks one result keeps (LOOMORA_PROGRESS_MAX_BOOKMARKS).
    public const int Max = 256;

    // The steps with `step` added, in ascending order. The caller checks that the step is new and that the list is not full.
    public static List<int> With(IReadOnlyList<int> steps, int step)
    {
        var next = new List<int>(steps) { step };
        next.Sort();
        return next;
    }

    // The JSON array the core takes: one {"step": n} object per step, "[]" for none. Throws ArgumentOutOfRangeException for
    // more than Max steps.
    public static string ToJson(IReadOnlyList<int> steps)
    {
        ArgumentOutOfRangeException.ThrowIfGreaterThan(steps.Count, Max);
        var array = new JsonArray();
        foreach (int step in steps)
            array.Add(new JsonObject { ["step"] = step });
        return array.ToJsonString();
    }

    // The steps of the member "bookmarks" of a result item, in ascending order. Empty when the member is absent or is not an
    // array. An element without an integer step is skipped.
    public static List<int> FromItem(JsonObject item)
    {
        var steps = new List<int>();
        if (item["bookmarks"] is JsonArray array)
        {
            foreach (JsonNode? node in array)
            {
                if (node is JsonObject mark && mark["step"] is JsonValue value && value.TryGetValue(out int step))
                    steps.Add(step);
            }
        }
        steps.Sort();
        return steps;
    }

    // Replaces the bookmarks of a result by the steps, through the editor handle (the caller runs it in ProjectSession.EditAsync).
    // Returns the backend code, 0 when the list is written.
    public static int Store(nint editor, uint result, IReadOnlyList<int> steps) =>
        Native.EditorSetResultBookmarks(editor, result, ToJson(steps));
}
