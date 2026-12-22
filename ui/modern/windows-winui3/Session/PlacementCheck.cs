// The check of the nail placement (loomora_placement_validate, contracts/c-api-placement.md, spec 005).
// Every rule is the backend's: this file only passes the input to it and reads its answer, the page holds no rule.
using System;
using System.Text;

namespace Loomora.WinUI.Session;

// The answer of the check: Passed when every rule holds; otherwise Field names the refused member (its JSON name) and
// Message says why, in English.
internal sealed record PlacementAnswer(bool Passed, string Field, string Message);

internal static unsafe class PlacementBackend
{
    private const int FieldCapacity = 128;
    private const int MessageCapacity = 512;

    // Checks the whole input of the run of `request` before any computation (loomora_placement_validate): the parameters,
    // the outline and the exclusions, as the run refuses them.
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
