// The check of the nail placement (loomora_placement_validate and loomora_placement_check, contracts/c-api-placement.md, spec 005).
// Every rule is the backend's: this file only passes the input to it and reads its answer, the page holds no rule.
using System;
using System.Text;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

// The answer of the check: Passed when every rule holds; otherwise Field names the refused member (its JSON name) and
// Message says why, in English.
internal sealed record PlacementAnswer(bool Passed, string Field, string Message);

internal static unsafe class PlacementBackend
{
    private const int FieldCapacity = 128;
    private const int MessageCapacity = 512;

    // The parameters of a placement with the offset of a composition (spec 007, D7): composition_offset_mm is [x, y] in
    // millimetres, as stored. The backend shifts the outline, the exclusions and the raster by minus the offset; the page does
    // not move the pixels itself, and the offset is never written into the layout's nails.
    internal static string WithOffset(string paramsJson, CompositionPoint offset)
    {
        JsonObject json = JsonNode.Parse(paramsJson) as JsonObject ?? new JsonObject();
        json["composition_offset_mm"] = new JsonArray(JsonValue.Create(offset.X), JsonValue.Create(offset.Y));
        return json.ToJsonString();
    }

    // Checks the parameters (the JSON of JobsEntry.PlacementJson) against the editor, without any computation.
    internal static PlacementAnswer Check(nint editor, string paramsJson, bool hasPicture)
    {
        var field = new byte[FieldCapacity];
        var message = new byte[MessageCapacity];
        int code;
        fixed (byte* fieldPointer = field)
        fixed (byte* messagePointer = message)
            code = Native.PlacementCheck(editor, paramsJson, hasPicture ? 1 : 0,
                                         fieldPointer, (nuint)field.Length, messagePointer, (nuint)message.Length);
        return Answer(code, field, message);
    }

    // Checks the whole input of the run of `request` before any computation (loomora_placement_validate): the rules of
    // Check, then the outline, the exclusions and the raster, as the run refuses them. Generate nails is enabled on Passed.
    internal static PlacementAnswer Validate(nint editor, PlacementRequest request)
    {
        var field = new byte[FieldCapacity];
        var message = new byte[MessageCapacity];
        int code = PlacementRunBackend.Validate(editor, request, field, message);
        return Answer(code, field, message);
    }

    // The answer of a check: the refused member and the backend's reason, or the code's text when the backend gave no reason.
    private static PlacementAnswer Answer(int code, byte[] field, byte[] message)
    {
        if (code == 0)
            return new PlacementAnswer(true, string.Empty, string.Empty);
        string reason = Decode(message);
        return new PlacementAnswer(false, Decode(field), reason.Length > 0 ? reason : ProjectSession.CodeText(code));
    }

    // The text of a NUL-terminated UTF-8 buffer.
    private static string Decode(byte[] buffer)
    {
        int length = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, length < 0 ? buffer.Length : length);
    }
}
