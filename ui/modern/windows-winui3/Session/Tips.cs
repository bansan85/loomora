// The tips of the Tips dialog (Prototype/TipsDialog.cs): a short title, a sentence or two, and a Segoe Fluent glyph each.
// The dialog opens on the tip after the last one it showed, which Settings keeps (settings.json, member "tip").
using System.Collections.Generic;

namespace Loomora.WinUI.Session;

internal sealed record Tip(string Glyph, string Title, string Text);

internal static class Tips
{
    public static IReadOnlyList<Tip> All { get; } = new[]
    {
        new Tip("", "Work faster with shortcuts",
            "Ctrl+N starts a new project, Ctrl+O opens one and Ctrl+S saves it. Ctrl+Shift+S saves it to another file."),
        new Tip("", "Drop a project on the window",
            "Drag a .loomora file from File Explorer onto the window to open it."),
        new Tip("", "Rename in place",
            "Click the project title in the title bar and type a new name. The change applies as you type."),
        new Tip("", "Reopen a recent project",
            "Click the small arrow next to Open to list the projects you opened lately."),
        new Tip("", "Look at the path up close",
            "On Compute path, click the drawing of a finished path to see it at its real size, then move the pointer to look around."),
        new Tip("", "Print the nail template",
            "Ctrl+P prints the nail template from any page."),
        new Tip("", "Weave with the keyboard",
            "In the Workshop, press Space or the right arrow for the next nail, and the left arrow for the previous one."),
        new Tip("", "Removing a recent project is safe",
            "The cross on a recent project removes it from the list only. The project file is never deleted."),
    };

    // The tip the dialog opens on: the one after `lastShown` (the index of the last tip shown, -1 when none), wrapping to the
    // first. An index outside the list, kept from a longer list, starts at the first tip.
    public static int StartIndex(int lastShown, int count)
    {
        if (count <= 0 || lastShown < 0 || lastShown >= count)
            return 0;
        return (lastShown + 1) % count;
    }

    // The index after `index` / before `index` in a list of `count` tips, wrapping around.
    public static int Next(int index, int count) => count <= 0 ? 0 : (index + 1) % count;

    public static int Previous(int index, int count) => count <= 0 ? 0 : (index + count - 1) % count;
}
