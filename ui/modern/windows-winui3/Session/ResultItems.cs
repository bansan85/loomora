// The results of the open project as the Project and Workshop pages need them: read from the editor (which holds the
// staged edits) or from the reader (a project that has not been edited yet), with the facts and the thumbnail of each
// taken from its item JSON, and whether it depends on a 3D frame (such a result is listed read-only, marked
// "3D, planned", and is not offered to the workshop or the exports). The rename keeps every member of the result but
// its name (loomora_editor_replace_item: a result's only change is its name); the removal is
// loomora_editor_remove_item, asked through DependentsDialog by the page. Source: tasks.md T078,
// contracts/ui-session.md (Pages, Workshop).
using System;
using System.Collections.Generic;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

// One result of the project: the members the pages show, and the whole JSON object it was read from.
internal sealed class ResultRecord
{
    public uint Id { get; init; }
    public string Name { get; init; } = string.Empty;
    public long Steps { get; init; }
    public int SpoolCount { get; init; }
    public bool Is3D { get; init; }
    public string? ThumbnailEntry { get; init; }
    public JsonObject Raw { get; init; } = new JsonObject();
}

internal static unsafe class ResultItems
{
    private static readonly JsonSerializerOptions Options = new JsonSerializerOptions
    {
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    // The results in display order; empty when there is no project.
    public static IReadOnlyList<ResultRecord> Read(ProjectSession session)
    {
        var results = new List<ResultRecord>();
        if (!session.HasProject)
            return results;
        HashSet<uint> frames3D = Frames3D(session);
        foreach (JsonObject item in Items(session, Native.KindResult))
            if (Describe(item, frames3D) is ResultRecord record)
                results.Add(record);
        return results;
    }

    // The thumbnail of a result (a PNG entry of the file), or null when there is none to read.
    public static byte[]? Thumbnail(ProjectSession session, ResultRecord record)
    {
        nint reader = session.ReaderHandle;
        if (record.ThumbnailEntry == null || reader == 0)
            return null;
        lock (BlockSources.ReaderLock)
            return ReadEntry(reader, record.ThumbnailEntry);
    }

    // The JSON that renames `old`: the same members, the name changed (the id is the argument of the call).
    public static string RenamedJson(ResultRecord old, string name)
    {
        var item = (JsonObject)old.Raw.DeepClone();
        item.Remove("id");
        item["name"] = name;
        return item.ToJsonString(Options);
    }

    // The item objects of a kind, in display order: the editor's array when the editor exists, else the reader's items.
    private static IReadOnlyList<JsonObject> Items(ProjectSession session, int kind)
    {
        var objects = new List<JsonObject>();
        nint editor = session.EditorHandle;
        if (editor != 0)
        {
            byte[]? json = TwoCalls((buffer, capacity) => Native.EditorItemsJson(editor, kind, buffer, capacity));
            try
            {
                if (json != null && JsonNode.Parse(json) is JsonArray array)
                    foreach (JsonNode? node in array)
                        if (node is JsonObject item)
                            objects.Add(item);
            }
            catch (JsonException)
            {
                // an unreadable list is shown as empty
            }
            return objects;
        }
        nint reader = session.ReaderHandle;
        if (reader == 0)
            return objects;
        foreach (uint id in session.Items(kind))
        {
            byte[]? json;
            lock (BlockSources.ReaderLock)
                json = TwoCalls((buffer, capacity) => Native.ProjectItemJson(reader, kind, id, buffer, capacity));
            try
            {
                if (json != null && JsonNode.Parse(json) is JsonObject item)
                    objects.Add(item);
            }
            catch (JsonException)
            {
                // an item that cannot be read is left out
            }
        }
        return objects;
    }

    // The identifiers of the frames whose kind is 3d (a result on such a frame is listed read-only).
    private static HashSet<uint> Frames3D(ProjectSession session)
    {
        var ids = new HashSet<uint>();
        foreach (JsonObject frame in Items(session, Native.KindFrame))
            if (Id(frame, "id") is uint id && Text(frame, "kind") == "3d")
                ids.Add(id);
        return ids;
    }

    private static ResultRecord? Describe(JsonObject item, HashSet<uint> frames3D)
    {
        if (Id(item, "id") is not uint id)
            return null;
        uint frame = Id(item, "frame") ?? 0;
        return new ResultRecord
        {
            Id = id,
            Name = Text(item, "name") ?? string.Empty,
            Steps = Integer(item, "steps") ?? 0,
            SpoolCount = item["spools"] is JsonArray spools ? spools.Count : 0,
            Is3D = frames3D.Contains(frame),
            ThumbnailEntry = item["thumbnail"] is JsonObject thumbnail ? Text(thumbnail, "entry") : null,
            Raw = item,
        };
    }

    private static uint? Id(JsonObject item, string member) =>
        item[member] is JsonValue value && value.TryGetValue(out uint id) ? id : null;

    private static long? Integer(JsonObject item, string member) =>
        item[member] is JsonValue value && value.TryGetValue(out long number) ? number : null;

    private static string? Text(JsonObject item, string member) =>
        item[member] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    // The two-call convention of the C API: the length needed, then the bytes. Null on an error.
    private delegate long ByteReader(byte* buffer, nuint capacity);

    private static byte[]? TwoCalls(ByteReader read)
    {
        long needed = read(null, 0);
        if (needed < 0)
            return null;
        byte[] bytes = new byte[needed];
        if (needed == 0)
            return bytes;
        fixed (byte* pointer = bytes)
            return read(pointer, (nuint)bytes.Length) == needed ? bytes : null;
    }

    private static byte[]? ReadEntry(nint reader, string entry)
    {
        long size = Native.ProjectEntrySize(reader, entry);
        if (size < 0)
            return null;
        byte[] bytes = new byte[size];
        if (size == 0)
            return bytes;
        fixed (byte* buffer = bytes)
            return Native.ProjectReadEntry(reader, entry, 0, buffer, (nuint)bytes.Length) == size ? bytes : null;
    }
}
