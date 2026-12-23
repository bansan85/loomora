// The result rows of the Project and Workshop pages: one row per result of the open project, with its thumbnail and
// facts from the item JSON (Session/ResultItems.cs), and the Rename / Delete menu of the row. Rename is replace_item
// (the name only) and Delete is remove_item after the person confirmed; both go through the session. A result that
// depends on a 3D frame is listed read-only, marked "3D, planned", and its menu is disabled with that reason. A light
// project disables the menu with the session's reason. Source: tasks.md T078, contracts/ui-session.md (Pages).
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Storage.Streams;

namespace Loomora.WinUI.Prototype;

// A result as a row of a list: its record, its thumbnail, the facts, and the state of its menu.
internal sealed class ResultRow
{
    internal ResultRow(ResultRecord record, string idPrefix, Microsoft.UI.Xaml.Media.ImageSource? thumbnail, string? blocked)
    {
        Record = record;
        Thumbnail = thumbnail;
        CanEdit = blocked == null;
        EditHelp = blocked ?? "Rename or delete this result.";
        ActionsId = idPrefix + ".result" + record.Id + "-actions-button";
        ContinueId = idPrefix + ".result" + record.Id + "-continue-button";
        StartId = idPrefix + ".result" + record.Id + "-start-button";
    }

    // The name a screen reader gives the row of a list (the peer of a row is named after ToString()).
    public override string ToString() => Name;

    public ResultRecord Record { get; }

    public uint Id => Record.Id;

    public string Name => Record.Name;

    public Microsoft.UI.Xaml.Media.ImageSource? Thumbnail { get; }

    public string Facts => Count(Record.Steps, "step") + ", " + Count(Record.SpoolCount, "spool")
                           + (Record.Engine is { } engine ? ", " + engine.Text : string.Empty);

    // The label of a 3D result, empty for the others.
    public string Summary => Record.Is3D ? "3D, planned" : string.Empty;

    public Visibility SummaryVisibility => Record.Is3D ? Visibility.Visible : Visibility.Collapsed;

    public bool CanEdit { get; }

    public string EditHelp { get; }

    public string ActionsName => "Rename or delete " + Name;

    public string ActionsId { get; }

    // The row button of the workshop lists that continues a path in progress, and the one that starts a path.
    public string ContinueId { get; }

    public string ContinueName => "Continue " + Name;

    public string StartId { get; }

    public string StartName => "Start a new path from " + Name;

    // The nail step reached in this session (the workshop keeps it; 0 when not started).
    public int Step { get; set; }

    public double MaxValue => Record.Steps;

    public double Value => Step;

    public string Progress => Step > 0 ? "Step " + Step + " of " + Record.Steps : "Not started";

    private static string Count(long number, string noun) => number + " " + noun + (number == 1 ? "" : "s");
}

internal static class ResultRowSource
{
    // One menu action at a time: a dialog is already open otherwise.
    private static bool busy;

    // The rows of the open project in display order. The workshop leaves out the results on a 3D frame (they are
    // not offered to it); the Project page lists them read-only.
    // `records` is what ResultItems.Read returned when the caller already has it (the Project page reads it to compare
    // it with the rows it shows); null reads it here.
    public static async Task<List<ResultRow>> LoadAsync(ProjectSession session, string idPrefix, bool forWorkshop,
                                                        IReadOnlyList<ResultRecord>? records = null)
    {
        var rows = new List<ResultRow>();
        string? readOnly = ReadOnly.Reason(session);
        foreach (ResultRecord record in records ?? ResultItems.Read(session))
        {
            if (forWorkshop && record.Is3D)
                continue;
            string? blocked = record.Is3D
                ? "3D, planned. " + Unavailable.Find("support.3d")?.Reason
                : readOnly;
            Microsoft.UI.Xaml.Media.ImageSource? thumbnail = await ThumbnailAsync(ResultItems.Thumbnail(session, record));
            rows.Add(new ResultRow(record, idPrefix, thumbnail, blocked));
        }
        return rows;
    }

    // What the rows of `records` show, without decoding a thumbnail: the project, whether its results are read-only,
    // and the whole item JSON of each result (id, name, facts, frame, thumbnail entry, format and size). Two equal
    // keys give the same rows, so a list that shows one of them need not be rebuilt for the other.
    public static string KeyOf(ProjectSession session, IReadOnlyList<ResultRecord> records)
    {
        var key = new System.Text.StringBuilder();
        key.Append(session.HasProject ? session.ProjectId ?? session.Path ?? string.Empty : string.Empty);
        key.Append((char)10).Append(ReadOnly.Reason(session));
        foreach (ResultRecord record in records)
            key.Append((char)10).Append(record.Is3D ? '3' : '2').Append(record.Raw.ToJsonString());
        return key.ToString();
    }

    // True while the menu of a row is open: the list the menu belongs to must not be replaced meanwhile.
    public static bool IsMenuOpen { get; private set; }

    // Raised when the menu of a row has closed, for the pages that put off a rebuild of their list.
    public static event EventHandler? MenuClosed;

    // Opens the menu of a row: Rename and Delete. Nothing is shown for a row whose menu is disabled.
    public static void ShowMenu(FrameworkElement anchor, ResultRow row)
    {
        if (!row.CanEdit)
            return;
        ProjectSession session = ProjectState.Session;
        var rename = new MenuFlyoutItem { Text = "Rename" };
        rename.Click += async (sender, args) => await RunAsync(() => RenameAsync(session, anchor.XamlRoot, row));
        AutomationProperties.SetAutomationId(rename, "result-menu.rename-menu-item");
        var delete = new MenuFlyoutItem { Text = "Delete" };
        AutomationProperties.SetAutomationId(delete, "result-menu.delete-menu-item");
        delete.Click += async (sender, args) => await RunAsync(() => DeleteAsync(session, anchor.XamlRoot, row));

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(rename);
        flyout.Items.Add(delete);
        flyout.Closed += (sender, args) =>
        {
            IsMenuOpen = false;
            MenuClosed?.Invoke(null, EventArgs.Empty);
        };
        IsMenuOpen = true;
        try
        {
            flyout.ShowAt(anchor);
        }
        catch (Exception)
        {
            IsMenuOpen = false;
            throw;
        }
    }

    private static async Task RunAsync(Func<Task> action)
    {
        if (busy)
            return;
        busy = true;
        try
        {
            await action();
        }
        finally
        {
            busy = false;
        }
    }

    // The name only changes (replace_item keeps every other member of the result as stored).
    private static async Task RenameAsync(ProjectSession session, Microsoft.UI.Xaml.XamlRoot root, ResultRow row)
    {
        string? name = await WorkshopDialogs.RenameAsync(root, row.Name);
        if (name == null || name == row.Name)
            return;
        string newName = name;
        SessionResult result = await session.EditAsync(editor =>
            Native.EditorReplaceItem(editor, Native.KindResult, row.Id, ResultItems.RenamedJson(row.Record, newName), 0));
        if (!result.Succeeded)
            Notice.Error("Rename of \"" + row.Name + "\"", result.Reason, result.Unchanged,
                         "Try the name again when the project is ready.");
    }

    // Removal after the person confirmed. A result has no dependents, so the dependents dialog is not shown.
    private static async Task DeleteAsync(ProjectSession session, Microsoft.UI.Xaml.XamlRoot root, ResultRow row)
    {
        bool accepted = await Notice.ConfirmAsync(root, "Delete this result?",
            "\"" + row.Name + "\" is removed from the project. The change is kept in the project until you save it.",
            "Delete");
        if (!accepted)
            return;
        SessionResult removed = await DependentsDialog.EditAsync(root, session,
            (editor, confirm) => Native.EditorRemoveItem(editor, Native.KindResult, row.Id, confirm),
            Native.KindResult, row.Id, DependentsChange.Remove, "Removing the result \"" + row.Name + "\"");
        if (removed.Cancelled)
            return;
        if (!removed.Succeeded)
            Notice.Error("Removal of \"" + row.Name + "\"", removed.Reason, removed.Unchanged,
                         "Try again when the project is ready.");
    }

    private static async Task<Microsoft.UI.Xaml.Media.ImageSource?> ThumbnailAsync(byte[]? png)
    {
        if (png == null)
            return null;
        try
        {
            using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(png.AsBuffer());
            stream.Seek(0);
            BitmapImage bitmap = new BitmapImage();
            await bitmap.SetSourceAsync(stream);
            return bitmap;
        }
        catch (Exception)
        {
            return null; // a thumbnail that cannot be decoded is left out; the row keeps its name and facts
        }
    }
}
