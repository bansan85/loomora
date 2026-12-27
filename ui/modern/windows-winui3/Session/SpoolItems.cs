// The spools of the open project as the Spools page needs them: read from the editor (which holds the staged
// edits) or from the reader (a project that has not been edited yet), and the JSON of the spool the editor
// takes (loomora_editor_add_spool, loomora_editor_replace_item). The rules of a spool (opacity, diameter,
// colour, name length) are the backend's: a refused value comes back as the reason of the call. A changed
// spool keeps every member of the spool it replaces except the ones the person changed, so the colour,
// opacity, material and domain that the page does not edit (or that the person left alone) are kept as they
// were. Source: docs/implementation/specs/004-winui3-functional-ui/tasks.md T065, contracts/ui-session.md (Spools).
using System;
using System.Collections.Generic;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

// One spool of the project: the members the page shows, and the whole JSON object it was read from.
internal sealed class SpoolRecord
{
    public uint Id { get; init; }
    public string Name { get; init; } = string.Empty;
    public string Colour { get; init; } = "#000000";
    public double Opacity { get; init; } = 1;
    public double DiameterMm { get; init; }
    public double? AvailableLengthMm { get; init; }
    public JsonObject Raw { get; init; } = new JsonObject();
}

internal static unsafe class SpoolItems
{
    // Millimetres in a metre: the page types the length in metres, the file holds millimetres.
    internal const double MillimetresPerMetre = 1000;

    // The length in millimetres of a length typed in metres, as typed (no rounding).
    internal static double LengthMmOf(double metres) => metres * MillimetresPerMetre;

    // The name, the colour, the opacity, the diameter (mm) and the length (m) of a new spool: the values the Spools page opens with.
    internal const string NewName = "Spool";
    internal const string NewColour = "#000000";
    internal const double NewOpacity = 0.1;
    internal const double NewDiameterMm = 0.1;
    internal const double NewLengthMetres = 1000;

    private static readonly JsonSerializerOptions Options = new JsonSerializerOptions
    {
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    // The spools in display order; empty when there is no project.
    public static IReadOnlyList<SpoolRecord> Read(ProjectSession session)
    {
        var spools = new List<SpoolRecord>();
        if (!session.HasProject)
            return spools;
        if (session.EditorHandle != 0)
        {
            byte[]? json = TwoCalls((buffer, capacity) =>
                Native.EditorItemsJson(session.EditorHandle, Native.KindSpool, buffer, capacity));
            if (json == null)
                return spools;
            try
            {
                if (JsonNode.Parse(json) is JsonArray array)
                    foreach (JsonNode? node in array)
                        if (node is JsonObject item && Describe(item) is SpoolRecord record)
                            spools.Add(record);
            }
            catch (JsonException)
            {
                // an unreadable list is shown as empty
            }
            return spools;
        }
        nint reader = session.ReaderHandle;
        if (reader == 0)
            return spools;
        foreach (uint id in session.Items(Native.KindSpool))
        {
            byte[]? json;
            lock (BlockSources.ReaderLock)
                json = TwoCalls((buffer, capacity) =>
                    Native.ProjectItemJson(reader, Native.KindSpool, id, buffer, capacity));
            if (json == null)
                continue;
            try
            {
                if (JsonNode.Parse(json) is JsonObject item && Describe(item) is SpoolRecord record)
                    spools.Add(record);
            }
            catch (JsonException)
            {
                // a spool that cannot be read is left out
            }
        }
        return spools;
    }

    // The JSON of a new spool: with its opacity, and the length in millimetres.
    public static string NewJson(string name, string colour, double opacity, double diameterMm, double lengthMm)
    {
        var item = new JsonObject
        {
            ["name"] = name,
            ["color"] = colour,
            ["opacity"] = opacity,
            ["diameter_mm"] = diameterMm,
            ["available_length_mm"] = lengthMm,
        };
        return item.ToJsonString(Options);
    }

    // The JSON that replaces `old`: the same members with the name, and the colour, opacity, diameter or available
    // length only when the person changed them (null: left as they were, down to the number text).
    public static string ChangedJson(SpoolRecord old, string name, string? colour, double? opacity,
                                     double? diameterMm, double? lengthMm)
    {
        var item = (JsonObject)old.Raw.DeepClone();
        item.Remove("id");
        item["name"] = name;
        if (colour != null)
            item["color"] = colour;
        if (opacity.HasValue)
            item["opacity"] = opacity.Value;
        if (diameterMm.HasValue)
            item["diameter_mm"] = diameterMm.Value;
        if (lengthMm.HasValue)
            item["available_length_mm"] = lengthMm.Value;
        return item.ToJsonString(Options);
    }

    private static SpoolRecord? Describe(JsonObject item)
    {
        if (!(item["id"] is JsonValue idValue) || !idValue.TryGetValue(out uint id))
            return null;
        return new SpoolRecord
        {
            Id = id,
            Name = Text(item, "name") ?? string.Empty,
            Colour = Text(item, "color") ?? "#000000",
            Opacity = Number(item, "opacity") ?? 1,
            DiameterMm = Number(item, "diameter_mm") ?? 0,
            AvailableLengthMm = Number(item, "available_length_mm"),
            Raw = item,
        };
    }

    private static string? Text(JsonObject item, string member) =>
        item[member] is JsonValue value && value.TryGetValue(out string? text) ? text : null;

    private static double? Number(JsonObject item, string member) =>
        item[member] is JsonValue value && value.TryGetValue(out double number) ? number : null;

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
}
