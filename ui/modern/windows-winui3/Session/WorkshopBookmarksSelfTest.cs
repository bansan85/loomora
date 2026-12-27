// The workshop bookmarks as the project holds them: an empty list is written as [], each step is one {"step": n} object, a
// 257th bookmark is refused, and the member "bookmarks" of a result item is read back in ascending order, with a damaged
// element skipped. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

internal static class WorkshopBookmarksSelfTest
{
    internal static void Run(List<string> failures)
    {
        Expect(failures, WorkshopBookmarks.Max == 256, "the workshop bookmark limit is not 256");
        Expect(failures, WorkshopBookmarks.ToJson(Array.Empty<int>()) == "[]",
               "an empty bookmark list is not written as []");
        Expect(failures, WorkshopBookmarks.ToJson(new[] { 3, 12 }) == "[{\"step\":3},{\"step\":12}]",
               "the steps 3 and 12 are not written as one step object each");
        Expect(failures, WorkshopBookmarks.ToJson(WorkshopBookmarks.With(Array.Empty<int>(), 3)) == "[{\"step\":3}]",
               "a bookmark added to an empty list is not kept");
        Expect(failures, WorkshopBookmarks.With(new[] { 5 }, 2).SequenceEqual(new[] { 2, 5 }),
               "a bookmark added is not kept in ascending order");

        Expect(failures, ReadItem("[{\"step\":12},{\"step\":3}]").SequenceEqual(new[] { 3, 12 }),
               "the bookmarks of a result item are not read back in ascending order");
        Expect(failures, ReadItem("[{\"step\":5},\"x\",{\"step\":\"2\"},{\"other\":1}]").SequenceEqual(new[] { 5 }),
               "a damaged element of the bookmarks is not skipped");
        Expect(failures, WorkshopBookmarks.FromItem(new JsonObject()).Count == 0,
               "a result item without the member has bookmarks");

        var steps = new List<int> { 1, 40, 256 };
        var stored = new JsonObject { ["bookmarks"] = JsonNode.Parse(WorkshopBookmarks.ToJson(steps)) };
        Expect(failures, WorkshopBookmarks.FromItem(stored).SequenceEqual(steps),
               "the bookmarks written are not read back");

        var full = Enumerable.Range(1, WorkshopBookmarks.Max).ToList();
        Expect(failures, WorkshopBookmarks.FromItem(new JsonObject { ["bookmarks"] = JsonNode.Parse(WorkshopBookmarks.ToJson(full)) }).Count
               == WorkshopBookmarks.Max, "256 bookmarks are not all kept");
        Expect(failures, Refuses(() => WorkshopBookmarks.ToJson(full.Append(WorkshopBookmarks.Max + 1).ToList())),
               "a 257th bookmark is not refused");
    }

    // The steps of the member "bookmarks" of an item whose value is the JSON text given.
    private static List<int> ReadItem(string bookmarks) =>
        WorkshopBookmarks.FromItem(new JsonObject { ["bookmarks"] = JsonNode.Parse(bookmarks) });

    private static bool Refuses(Action action)
    {
        try
        {
            action();
            return false;
        }
        catch (ArgumentOutOfRangeException)
        {
            return true;
        }
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
