// The results of the open project as the Project and Workshop pages need them: read from the editor (which holds the
// staged edits) or from the reader (a project that has not been edited yet), with the facts and the thumbnail of each
// taken from its item JSON, the engine of each taken from its settings.json (spec 009), and whether it depends on a 3D
// frame (such a result is listed read-only, marked "3D, planned", and is not offered to the workshop or the exports).
// The rename keeps every member of the result but its name (loomora_editor_replace_item: a result's only change is its
// name). The removal is loomora_editor_remove_item, asked through DependentsDialog by the page. Source: tasks.md T078,
// contracts/ui-session.md (Pages, Workshop), contracts/ui-compute-path-engine.md (Saved result).
using System;
using System.Collections.Generic;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

// The engine of a result, from the settings object of its settings.json (spec 009): the engine requested ("auto", "cpu" or
// "gpu"), the engine used ("cpu" or "gpu") and the adapter name, empty unless the GPU ran.
internal sealed record ResultEngine(string Requested, string Used, string Adapter)
{
    // The two facts a result lists, in the words of the engine control: "Engine requested: Auto, Engine used: GPU (adapter)".
    public string Text => "Engine requested: " + RequestedName + ", Engine used: " + UsedName;

    private string RequestedName => Requested switch
    {
        "auto" => "Auto",
        "cpu" => "CPU",
        _ => "GPU",
    };

    private string UsedName => Used != "gpu" ? "CPU" : Adapter.Length == 0 ? "GPU" : "GPU (" + Adapter + ")";
}

// One result of the project: the members the pages show, and the whole JSON object it was read from.
internal sealed class ResultRecord
{
    public uint Id { get; init; }
    public string Name { get; init; } = string.Empty;
    public long Steps { get; init; }
    public int SpoolCount { get; init; }
    public bool Is3D { get; init; }
    public string? ThumbnailEntry { get; init; }

    // Null for a result saved before spec 009, or whose settings have no engine members.
    public ResultEngine? Engine { get; init; }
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
            if (Describe(session, item, frames3D) is ResultRecord record)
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

    private static ResultRecord? Describe(ProjectSession session, JsonObject item, HashSet<uint> frames3D)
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
            Engine = ReadEngine(session, item),
            Raw = item,
        };
    }

    // The engine members of the settings.json the item refers to (its "settings" entry, full profile only). Null when the item
    // has no settings, the entry is absent or is not JSON, or its engine members are missing or unknown. Unknown members are
    // ignored. Read on the UI thread, as the item JSON is.
    private static ResultEngine? ReadEngine(ProjectSession session, JsonObject item)
    {
        if (item["settings"] is not JsonObject reference || Text(reference, "entry") is not string entry)
            return null;
        byte[]? bytes;
        lock (BlockSources.ReaderLock)
            bytes = session.ReadEntry(entry);
        if (bytes == null)
            return null;
        try
        {
            if (JsonNode.Parse(bytes) is not JsonObject settings)
                return null;
            string requested = Text(settings, "engine_requested") ?? string.Empty;
            string used = Text(settings, "engine") ?? string.Empty;
            if (requested is not ("auto" or "cpu" or "gpu") || used is not ("cpu" or "gpu"))
                return null;
            return new ResultEngine(requested, used, Text(settings, "gpu_adapter") ?? string.Empty);
        }
        catch (JsonException)
        {
            return null; // a settings entry that is not JSON gives no engine facts, as a missing one does
        }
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
