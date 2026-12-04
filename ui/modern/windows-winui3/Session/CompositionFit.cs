// The containment check of a composition (loomora_composition_fit_check, contracts/c-api.md section 1, spec 007 D6).
// Every rule is the backend's: this file passes the ids to it and reads its answer, the page holds no rule.
// The offset checked is the one stored with the layout (loomora_editor_layout_set_offset), not a parameter.
using System;
using System.Text;

namespace Loomora.WinUI.Session;

// The answer of the check: Fits when every nail of the layout lies inside the support once shifted by the offset;
// otherwise Field names the refused member ("offset", "frame" or "layout") and Message says why, in English.
public sealed record CompositionFitAnswer(bool Fits, string Field, string Message);

internal static unsafe class CompositionFitBackend
{
    private const int FieldCapacity = 128;
    private const int MessageCapacity = 512;

    // Checks the layout of `frame` against its support, shifted by the offset stored with the layout, without changing
    // the editor.
    internal static CompositionFitAnswer Check(nint editor, uint frame, uint layout)
    {
        var field = new byte[FieldCapacity];
        var message = new byte[MessageCapacity];
        int code;
        fixed (byte* fieldPointer = field)
        fixed (byte* messagePointer = message)
            code = Native.CompositionFitCheck(editor, frame, layout,
                                              fieldPointer, (nuint)field.Length, messagePointer, (nuint)message.Length);
        if (code == 0)
            return new CompositionFitAnswer(true, string.Empty, string.Empty);
        string reason = Decode(message);
        return new CompositionFitAnswer(false, Decode(field),
                                        reason.Length > 0 ? reason : ProjectSession.CodeText(code));
    }

    // The text of a NUL-terminated UTF-8 buffer.
    private static string Decode(byte[] buffer)
    {
        int length = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, length < 0 ? buffer.Length : length);
    }
}
