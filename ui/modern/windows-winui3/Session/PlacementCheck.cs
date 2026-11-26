// The check of the nail placement parameters (loomora_placement_check, contracts/c-api-placement.md, spec 005). Every rule
// is the backend's: this file only passes the parameters to it and reads its answer, the page holds no rule.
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
