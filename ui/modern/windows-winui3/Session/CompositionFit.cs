// The containment check of a fixed nail set's offset (loomora_composition_fit_check, contracts/c-api.md section 1, spec 007 D6).
// Every rule is the backend's: this file passes the ids to it and reads its answer, the page holds no rule.
// Check tests the offset stored with the layout; CheckAt tests a candidate offset by storing it for the check (the layout's
// offset is set with loomora_editor_layout_set_offset).
using System;
using System.Globalization;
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

    // Checks the layout of `frame` at `candidate` (mm), the offset the layout holds being `stored`. The backend checks only the
    // offset stored with the layout, so the candidate is stored for the check and `stored` put back at once: on return the
    // editor holds `stored` again and the project stays unchanged. A candidate the backend refuses (not finite, unknown layout)
    // is a refusal. A `stored` that cannot be put back leaves the candidate in the editor: the project is marked edited first,
    // then the program stops.
    internal static CompositionFitAnswer CheckAt(ProjectSession session, uint frame, uint layout, (double X, double Y) stored,
                                                 (double X, double Y) candidate)
    {
        nint editor = session.EditorHandle;
        int rc = Native.EditorLayoutSetOffset(editor, layout, candidate.X, candidate.Y);
        if (rc != 0)
            return new CompositionFitAnswer(false, "offset", ProjectSession.CodeText(rc));
        try
        {
            return Check(editor, frame, layout);
        }
        finally
        {
            int restored = Native.EditorLayoutSetOffset(editor, layout, stored.X, stored.Y);
            if (MustMarkEdited(restored))
            {
                session.NotifyEdited();
                throw new InvalidOperationException("The stored offset of layout " + layout.ToString(CultureInfo.InvariantCulture)
                                                    + " could not be put back: " + ProjectSession.CodeText(restored));
            }
        }
    }

    // Whether a candidate check must mark the project edited, given the code of putting the stored offset back: a code other
    // than 0 leaves the candidate in the editor, so a later save would write it.
    internal static bool MustMarkEdited(int restoreCode) => restoreCode != 0;

    // The text of a NUL-terminated UTF-8 buffer.
    private static string Decode(byte[] buffer)
    {
        int length = Array.IndexOf(buffer, (byte)0);
        return Encoding.UTF8.GetString(buffer, 0, length < 0 ? buffer.Length : length);
    }
}
