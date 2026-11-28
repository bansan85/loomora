// The recent projects: the member "recent" of settings.json (data-model.md). The most recent first, at most 10 entries,
// each with the path of the project, its title and the time it was last opened (UTC, from Clock). A path is compared
// case-insensitively on Windows. The list is kept in memory until Save, which writes it into the same file as the
// settings and keeps the settings members. Source: tasks.md T092, data-model.md (application settings file).
using System;
using System.Collections.Generic;
using System.Text.Json.Serialization;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// One recent project: its path, its title and its last opening (YYYY-MM-DDTHH:MM:SSZ, UTC).
// Its text is the title: the name that a list item takes from it (the accessible name of the row).
internal sealed record RecentEntry(string Path, string Title, string OpenedAt)
{
    public override string ToString() => Title;
}

// An entry as stored: every member is nullable, so a damaged entry is skipped when the list is read.
internal sealed class RecentFileEntry
{
    [JsonPropertyName("path")]
    public string? Path { get; set; }

    [JsonPropertyName("title")]
    public string? Title { get; set; }

    [JsonPropertyName("opened_at")]
    public string? OpenedAt { get; set; }
}

// The recent projects, the most recent first. Add and Remove change the list in memory and raise Changed; Save writes it.
internal sealed class Recents
{
    // The most entries kept; the oldest one is dropped when an entry is added beyond it.
    internal const int MaxEntries = 10;

    // Paths are compared without case on Windows, as the file system does.
    private static readonly StringComparison PathComparison =
        OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;

    private readonly List<RecentEntry> entries;

    private Recents(List<RecentEntry> entries)
    {
        this.entries = entries;
    }

    // Raised after Add or Remove changed the list.
    public event EventHandler? Changed;

    // The entries, the most recent first. A read-only view of the list: Add and Remove change it.
    public IReadOnlyList<RecentEntry> Entries => entries.AsReadOnly();

    // Reads the list from settings.json. A missing or corrupt file gives an empty list. A damaged entry is skipped, a
    // repeated path keeps its first entry, and the list stops at MaxEntries.
    public static Recents Load()
    {
        var list = new List<RecentEntry>();
        foreach (RecentFileEntry? stored in Settings.ReadFile().Recent ?? new List<RecentFileEntry>())
        {
            if (list.Count == MaxEntries)
                break;
            if (stored is null || string.IsNullOrEmpty(stored.Path) || IndexOf(list, stored.Path) >= 0)
                continue;
            list.Add(new RecentEntry(stored.Path, stored.Title ?? string.Empty, stored.OpenedAt ?? string.Empty));
        }
        return new Recents(list);
    }

    // Adds a project as the most recent one, or moves it to the top when it is already listed (its title and its time
    // are then updated). The oldest entry is dropped beyond MaxEntries.
    public void Add(string path, string title)
    {
        ArgumentException.ThrowIfNullOrEmpty(path);
        ArgumentNullException.ThrowIfNull(title);
        int index = IndexOf(entries, path);
        if (index >= 0)
            entries.RemoveAt(index);
        entries.Insert(0, new RecentEntry(path, title, Clock.UtcTimestamp()));
        if (entries.Count > MaxEntries)
        {
            for (int i = MaxEntries; i < entries.Count; i++)
                RecentThumbnails.Delete(entries[i].Path);
            entries.RemoveRange(MaxEntries, entries.Count - MaxEntries);
        }
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Removes a project from the list. Nothing changes when the project is not listed.
    public void Remove(string path)
    {
        ArgumentNullException.ThrowIfNull(path);
        if (entries.RemoveAll(entry => SamePath(entry.Path, path)) > 0)
        {
            RecentThumbnails.Delete(path);
            Changed?.Invoke(this, EventArgs.Empty);
        }
    }

    // Raises Changed without changing the list: the rows read their thumbnail files when they are rebuilt, so this
    // tells them that a thumbnail file was written (a save, or a composition saved).
    public void NotifyRowsChanged() => Changed?.Invoke(this, EventArgs.Empty);

    // Writes the list into settings.json. The settings members of the file are kept as they are.
    public void Save()
    {
        SettingsFile file = Settings.ReadFile();
        file.Recent = entries.ConvertAll(entry => new RecentFileEntry
        {
            Path = entry.Path,
            Title = entry.Title,
            OpenedAt = entry.OpenedAt,
        });
        AppData.WriteJsonAtomic(Settings.FileName, file);
    }

    // Whether two paths name the same project: compared without case on Windows.
    internal static bool SamePath(string? a, string? b) => string.Equals(a, b, PathComparison);

    private static int IndexOf(List<RecentEntry> list, string path)
    {
        for (int i = 0; i < list.Count; i++)
        {
            if (SamePath(list[i].Path, path))
                return i;
        }
        return -1;
    }
}
