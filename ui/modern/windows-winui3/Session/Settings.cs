// The application settings: the theme, the winding convention, the pace beep, the visual pulse, the workshop mode and
// pace, and the export choices of the light projects, kept in settings.json of the data folder (AppData.Root), as
// data-model.md gives them. They are presentation preferences, never written into a project file. The same file holds
// the recent projects (Recents.cs): each class changes only its own members when it saves, so a save of one keeps the
// other. A missing or corrupt file, or a value that is not in its token list, gives the default. Source: tasks.md T092,
// data-model.md (application settings file), spec FR-028, requirements §12.1.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Prototype.Pages;

namespace Loomora.WinUI.Session;

// settings.json as stored: every member, nullable, so a missing or null member is read as its default.
internal sealed class SettingsFile
{
    [JsonPropertyName("theme")]
    public string? Theme { get; set; }

    [JsonPropertyName("winding")]
    public string? Winding { get; set; }

    [JsonPropertyName("pace_beep")]
    public bool? PaceBeep { get; set; }

    [JsonPropertyName("visual_pulse")]
    public bool? VisualPulse { get; set; }

    // The workshop mode: "manual", "automatic" or "voice", the radios of the workshop.
    [JsonPropertyName("workshop_mode")]
    public string? WorkshopMode { get; set; }

    // The workshop pace in seconds per nail, from 3 to 10.
    [JsonPropertyName("workshop_pace")]
    public int? WorkshopPace { get; set; }

    [JsonPropertyName("recent")]
    public List<RecentFileEntry>? Recent { get; set; }

    // The index of the last tip the Tips dialog showed (Session/Tips.cs).
    [JsonPropertyName("tip")]
    public int? Tip { get; set; }

    // The export object of each light project, by its key (Settings.ExportChoiceKey).
    [JsonPropertyName("export_choices")]
    public Dictionary<string, JsonObject>? ExportChoices { get; set; }
}

// The settings of the application: Load reads them at start, a setter changes one value in memory and raises Changed
// when the value differs, and Save writes them, so the change is kept between runs.
internal sealed class Settings
{
    internal const string FileName = "settings.json";

    // The defaults. The theme follows the system (§12.1), the winding convention is relative to travel (the first
    // choice of the Settings page), the pace beep and the visual pulse are off (the toggles of the pages start off),
    // the workshop starts in manual mode at 5 seconds per nail.
    internal const string DefaultTheme = "system";
    internal const string DefaultWinding = "travel";
    internal const string DefaultWorkshopMode = "manual";
    internal const int DefaultWorkshopPace = 5;

    // The pace range of the workshop, in seconds per nail.
    internal const int MinWorkshopPace = 3;
    internal const int MaxWorkshopPace = 10;

    // The token lists of data-model.md.
    private static readonly string[] Themes = { "system", "light", "dark" };
    private static readonly string[] Windings = { "travel", "dial", "technical" };
    private static readonly string[] WorkshopModes = { "manual", "automatic", "voice" };

    // The one instance of the application, read from settings.json at first use, so that every page and window shows
    // and changes the same values.
    private static Settings? current;

    private string theme;
    private string winding;
    private bool paceBeep;
    private bool visualPulse;
    private int lastTip;
    private string workshopMode;
    private int workshopPace;
    private readonly Dictionary<string, JsonObject> exportChoices;

    private Settings(string theme, string winding, bool paceBeep, bool visualPulse, int lastTip, string workshopMode,
                     int workshopPace, Dictionary<string, JsonObject> exportChoices)
    {
        this.theme = theme;
        this.winding = winding;
        this.paceBeep = paceBeep;
        this.visualPulse = visualPulse;
        this.lastTip = lastTip;
        this.workshopMode = workshopMode;
        this.workshopPace = workshopPace;
        this.exportChoices = exportChoices;
    }

    // Raised after a setter changed a value (not when it is set to the value it already has).
    public event EventHandler? Changed;

    // "system", "light" or "dark".
    public string Theme => theme;

    // "travel", "dial" or "technical": the winding convention of the workshop.
    public string Winding => winding;

    public bool PaceBeep => paceBeep;

    public bool VisualPulse => visualPulse;

    // The index of the last tip the Tips dialog showed; -1 when none was shown yet.
    public int LastTip => lastTip;

    // "manual", "automatic" or "voice": the mode of the workshop.
    public string WorkshopMode => workshopMode;

    // The seconds per nail of the workshop, from MinWorkshopPace to MaxWorkshopPace.
    public int WorkshopPace => workshopPace;

    // The settings in use: loaded at the first call. Pages and windows read and change this one instance.
    public static Settings Current => current ??= Load();

    // Reads settings.json. A value that is not in its token list gets its default; a corrupt file gives all the defaults.
    public static Settings Load()
    {
        SettingsFile file = ReadFile();
        return new Settings(
            OrDefault(file.Theme, Themes, DefaultTheme),
            OrDefault(file.Winding, Windings, DefaultWinding),
            file.PaceBeep ?? false,
            file.VisualPulse ?? false,
            file.Tip is >= 0 ? file.Tip.Value : -1,
            OrDefault(file.WorkshopMode, WorkshopModes, DefaultWorkshopMode),
            PaceOrDefault(file.WorkshopPace),
            file.ExportChoices ?? new Dictionary<string, JsonObject>());
    }

    // The key of the export choices of a light project: its full file path, compared without case on Windows.
    internal static string ExportChoiceKey(string path)
    {
        string full = Path.GetFullPath(path);
        return OperatingSystem.IsWindows() ? full.ToUpperInvariant() : full;
    }

    // The export object text stored for a light project file, or null when none is stored.
    public string? ExportChoice(string path) =>
        exportChoices.TryGetValue(ExportChoiceKey(path), out JsonObject? choice) ? choice.ToJsonString() : null;

    // Stores the export object text of a light project file. Raises Changed when the stored object differs. Throws
    // ArgumentException when the text is not a JSON object.
    public void SetExportChoice(string path, string json)
    {
        JsonObject value = JsonNode.Parse(json) as JsonObject
                           ?? throw new ArgumentException("The export choice is not a JSON object.", nameof(json));
        string key = ExportChoiceKey(path);
        if (exportChoices.TryGetValue(key, out JsonObject? stored) && stored.ToJsonString() == value.ToJsonString())
            return;
        exportChoices[key] = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Sets the theme. Throws ArgumentException for a value that is not a theme token.
    public void SetTheme(string value)
    {
        string token = Checked(value, Themes, "theme");
        if (token == theme)
            return;
        theme = token;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Sets the winding convention. Throws ArgumentException for a value that is not a winding token.
    public void SetWinding(string value)
    {
        string token = Checked(value, Windings, "winding");
        if (token == winding)
            return;
        winding = token;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    public void SetPaceBeep(bool value)
    {
        if (value == paceBeep)
            return;
        paceBeep = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    public void SetVisualPulse(bool value)
    {
        if (value == visualPulse)
            return;
        visualPulse = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Sets the index of the last tip shown. Throws ArgumentOutOfRangeException for a negative index.
    public void SetLastTip(int value)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(value);
        if (value == lastTip)
            return;
        lastTip = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Sets the workshop mode. Throws ArgumentException for a value that is not a workshop mode token.
    public void SetWorkshopMode(string value)
    {
        string token = Checked(value, WorkshopModes, "workshop mode");
        if (token == workshopMode)
            return;
        workshopMode = token;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Sets the workshop pace in seconds per nail. Throws ArgumentOutOfRangeException for a pace outside 3 to 10.
    public void SetWorkshopPace(int value)
    {
        ArgumentOutOfRangeException.ThrowIfLessThan(value, MinWorkshopPace);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(value, MaxWorkshopPace);
        if (value == workshopPace)
            return;
        workshopPace = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    // Writes the values into settings.json and keeps its recent list. Throws IOException when the folder cannot
    // be written.
    public void Save()
    {
        SettingsFile file = ReadFile();
        file.Theme = theme;
        file.Winding = winding;
        file.PaceBeep = paceBeep;
        file.VisualPulse = visualPulse;
        file.Tip = lastTip >= 0 ? lastTip : null;
        file.WorkshopMode = workshopMode;
        file.WorkshopPace = workshopPace;
        file.ExportChoices = exportChoices;
        file.Recent ??= new List<RecentFileEntry>();
        AppData.WriteJsonAtomic(FileName, file);
    }

    // The file as stored, or the defaults when it is missing or corrupt. Recents reads and writes the same file.
    internal static SettingsFile ReadFile() => AppData.ReadJsonOrDefault(FileName, new SettingsFile());

    private static string OrDefault(string? value, string[] tokens, string fallback) =>
        value is not null && Array.IndexOf(tokens, value) >= 0 ? value : fallback;

    // A pace from MinWorkshopPace to MaxWorkshopPace, or the default for a missing or out-of-range value.
    private static int PaceOrDefault(int? value) =>
        value is int pace && pace >= MinWorkshopPace && pace <= MaxWorkshopPace ? pace : DefaultWorkshopPace;

    private static string Checked(string value, string[] tokens, string name)
    {
        if (Array.IndexOf(tokens, value) < 0)
            throw new ArgumentException($"Not a {name} token: '{value}'.", nameof(value));
        return value;
    }

    // ---- self-test ----

    // The checks of the settings and of the recent list, without the UI: the defaults, a missing, corrupt or invalid
    // file, the change events, the save and load, the limit of 10 recent entries, the move to the top, and the sharing
    // of settings.json by both classes. Returns the failing checks, an empty list when all pass. The checks use a
    // temporary data folder; AppData.Root is restored afterwards.
    internal static IReadOnlyList<string> SelfTest()
    {
        var failures = new List<string>();
        string previous = AppData.Root;
        string folder = Path.Combine(Path.GetTempPath(), "loomora-selftest-" + Guid.NewGuid().ToString("N"));
        try
        {
            AppData.Root = folder;
            CheckSettings(failures);
            CheckWorkshopSettings(failures);
            CheckRecents(failures);
            HomeRulesSelfTest.Run(failures);
            ShapeFieldRulesSelfTest.Run(failures);
            FieldRulesSelfTest.Run(failures);
            NavigationSelfTest.Run(failures);
            DefaultsSelfTest.Run(failures);
            ExportSettingsSelfTest.Run(failures);
            NoStringSelfTest.Run(failures);
            StageFrameSelfTest.Run(failures);
            OutlineHandlesSelfTest.Run(failures);
            StageMappingSelfTest.Run(failures);
            NoNailZoneSelfTest.Run(failures);
            StringStageSelfTest.Run(failures);
            StringOrderSelfTest.Run(failures);
            StageClipSelfTest.Run(failures);
            StageViewSelfTest.Run(failures);
            PendingWheelZoomSelfTest.Run(failures);
            FixedStageKeySelfTest.Run(failures);
            LatestRunnerSelfTest.Run(failures);
            InputThreadMouseMoveFilterSelfTest.Run(failures);
            PostedWheelFilterSelfTest.Run(failures);
            PostedWheelRouterSelfTest.Run(failures);
            BlurCacheSelfTest.Run(failures);
            StoredThumbnailSelfTest.Run(failures);
            PreviewCopySelfTest.Run(failures);
            PathStringsSelfTest.Run(failures);
            StringPageSelfTest.Run(failures);
            ImagesPageSelfTest.Run(failures);
            MotifReadersSelfTest.Run(failures);
            ImageSetRulesSelfTest.Run(failures);
            StringsSelfTest.Run(failures);
            FixedNailsSelfTest.Run(failures);
            PlacementJsonSelfTest.Run(failures);
            PlacementRunSelfTest.Run(failures);
            SpinStepSelfTest.Run(failures);
            SpoolsPageSelfTest.Run(failures);
            PathExportPageSelfTest.Run(failures);
            PositioningPageSelfTest.Run(failures);
            WorkshopPageSelfTest.Run(failures);
            SupportsPageSelfTest.Run(failures);
            BusySelfTest.Run(failures);
            FileStampSelfTest.Run(failures);
            SpoolItemsSelfTest.Run(failures);
            NetworkModeSelfTest.Run(failures);
            WorkshopBookmarksSelfTest.Run(failures);
        }
        catch (Exception exception)
        {
            failures.Add("unexpected exception: " + exception.Message);
        }
        finally
        {
            AppData.Root = previous;
            DeleteFolder(folder);
        }
        return failures;
    }

    private static void CheckSettings(List<string> failures)
    {
        ClearFile();
        Expect(failures, IsDefault(Load()), "settings: the defaults when the file is missing");

        WriteRaw("{ not json");
        Expect(failures, IsDefault(Load()), "settings: the defaults when the file is corrupt");

        WriteRaw("{\"theme\":\"neon\",\"winding\":\"spiral\",\"pace_beep\":true,\"visual_pulse\":true}");
        Settings invalid = Load();
        Expect(failures, invalid.Theme == DefaultTheme && invalid.Winding == DefaultWinding && invalid.PaceBeep && invalid.VisualPulse,
            "settings: an unknown token gets its default, the flags are read");

        ClearFile();
        Settings changed = Load();
        int events = 0;
        changed.Changed += (_, _) => events++;
        changed.SetTheme("dark");
        changed.SetWinding("technical");
        changed.SetPaceBeep(true);
        changed.SetVisualPulse(true);
        changed.SetTheme("dark");
        Expect(failures, events == 4, "settings: Changed once per change, not for a value that is unchanged");
        try
        {
            changed.SetWinding("spiral");
            failures.Add("settings: an unknown winding token is refused");
        }
        catch (ArgumentException)
        {
        }
        changed.Save();
        Settings reloaded = Load();
        Expect(failures, reloaded.Theme == "dark" && reloaded.Winding == "technical" && reloaded.PaceBeep && reloaded.VisualPulse,
            "settings: the saved values are read back");
    }

    private static void CheckRecents(List<string> failures)
    {
        ClearFile();
        Expect(failures, Recents.Load().Entries.Count == 0, "recents: empty when the file is missing");

        WriteRaw("[1, 2");
        Expect(failures, Recents.Load().Entries.Count == 0, "recents: empty when the file is corrupt");

        ClearFile();
        Recents recents = Recents.Load();
        int events = 0;
        recents.Changed += (_, _) => events++;
        for (int i = 0; i < 12; i++)
            recents.Add("/projects/p" + i, "Title " + i);
        Expect(failures, events == 12, "recents: Changed raised by each Add");
        Expect(failures, recents.Entries.Count == 10, "recents: at most 10 entries");
        Expect(failures, recents.Entries[0].Path == "/projects/p11" && recents.Entries[9].Path == "/projects/p2",
            "recents: the newest first, the two oldest dropped");

        recents.Add("/projects/p5", "Renamed");
        IReadOnlyList<RecentEntry> list = recents.Entries;
        Expect(failures, list.Count == 10 && list[0].Path == "/projects/p5" && list[0].Title == "Renamed",
            "recents: an existing path moves to the top with its new title");
        Expect(failures, CountOf(list, "/projects/p5") == 1, "recents: an existing path is not duplicated");
        Expect(failures, IsTimestamp(list[0].OpenedAt), "recents: opened_at is a UTC timestamp");

        recents.Remove("/projects/p5");
        recents.Remove("/projects/unknown");
        Expect(failures, recents.Entries.Count == 9 && CountOf(recents.Entries, "/projects/p5") == 0,
            "recents: Remove drops the path, an unknown path changes nothing");
        Expect(failures, events == 14, "recents: Changed raised by Add and by a Remove that changes the list only");

        recents.Add("/PROJECTS/P11", "Upper case");
        Expect(failures, recents.Entries.Count == (OperatingSystem.IsWindows() ? 9 : 10),
            "recents: the path comparison is case-insensitive on Windows only");

        recents.Save();
        Settings settings = Load();
        settings.SetTheme("light");
        settings.Save();
        Expect(failures, SameList(Recents.Load().Entries, recents.Entries), "recents: the list is kept by a settings save");

        recents.Add("/projects/p0", "Again");
        recents.Save();
        Expect(failures, Load().Theme == "light", "settings: the theme is kept by a recents save");

        var stored = new List<string>();
        for (int i = 0; i < 12; i++)
            stored.Add("{\"path\":\"/p" + i + "\",\"title\":\"T" + i + "\",\"opened_at\":\"2026-01-01T00:00:00Z\"}");
        stored.Add("null");
        stored.Add("{\"path\":\"/p0\",\"title\":\"Duplicate\"}");
        stored.Add("{\"title\":\"No path\"}");
        WriteRaw("{\"recent\":[" + string.Join(",", stored) + "]}");
        IReadOnlyList<RecentEntry> loaded = Recents.Load().Entries;
        Expect(failures, loaded.Count == 10 && loaded[0].Path == "/p0" && loaded[9].Path == "/p9",
            "recents: a loaded list is capped at 10, without repeated or damaged entries");
    }

    // The workshop mode and pace: the defaults when the members are missing or out of their rule, and valid values read back.
    private static void CheckWorkshopSettings(List<string> failures)
    {
        ClearFile();
        WriteRaw("{\"theme\":\"dark\"}");
        Settings missing = Load();
        Expect(failures, missing.WorkshopMode == DefaultWorkshopMode && missing.WorkshopPace == DefaultWorkshopPace,
            "settings: the workshop mode and pace get their defaults when the members are missing");

        WriteRaw("{\"workshop_mode\":\"dance\",\"workshop_pace\":11}");
        Settings invalid = Load();
        Expect(failures, invalid.WorkshopMode == DefaultWorkshopMode && invalid.WorkshopPace == DefaultWorkshopPace,
            "settings: an unknown workshop mode and a pace above 10 get their defaults");

        WriteRaw("{\"workshop_pace\":2}");
        Expect(failures, Load().WorkshopPace == DefaultWorkshopPace, "settings: a pace below 3 gets the default");

        WriteRaw("{\"workshop_mode\":\"voice\",\"workshop_pace\":10}");
        Settings bounds = Load();
        Expect(failures, bounds.WorkshopMode == "voice" && bounds.WorkshopPace == 10,
            "settings: a valid workshop mode and the pace 10 are read back");

        ClearFile();
        Settings changed = Load();
        changed.SetWorkshopMode("automatic");
        changed.SetWorkshopPace(3);
        changed.Save();
        Settings reloaded = Load();
        Expect(failures, reloaded.WorkshopMode == "automatic" && reloaded.WorkshopPace == 3,
            "settings: the saved workshop mode and pace are read back");
        try
        {
            changed.SetWorkshopPace(11);
            failures.Add("settings: a pace above 10 is refused");
        }
        catch (ArgumentOutOfRangeException)
        {
        }
        try
        {
            changed.SetWorkshopMode("dance");
            failures.Add("settings: an unknown workshop mode is refused");
        }
        catch (ArgumentException)
        {
        }
    }

    private static bool IsDefault(Settings value) =>
        value.Theme == DefaultTheme && value.Winding == DefaultWinding && !value.PaceBeep && !value.VisualPulse && value.LastTip == -1
        && value.WorkshopMode == DefaultWorkshopMode && value.WorkshopPace == DefaultWorkshopPace;

    private static int CountOf(IReadOnlyList<RecentEntry> list, string path)
    {
        int count = 0;
        foreach (RecentEntry entry in list)
        {
            if (Recents.SamePath(entry.Path, path))
                count++;
        }
        return count;
    }

    private static bool SameList(IReadOnlyList<RecentEntry> a, IReadOnlyList<RecentEntry> b)
    {
        if (a.Count != b.Count)
            return false;
        for (int i = 0; i < a.Count; i++)
        {
            if (!a[i].Equals(b[i]))
                return false;
        }
        return true;
    }

    private static bool IsTimestamp(string value) =>
        DateTime.TryParseExact(value, "yyyy-MM-dd'T'HH:mm:ss'Z'", CultureInfo.InvariantCulture, DateTimeStyles.None, out _);

    private static void Expect(List<string> failures, bool passed, string check)
    {
        if (!passed)
            failures.Add(check);
    }

    // The same write for the checks of other files (HomeRulesSelfTest).
    internal static void WriteRawForTest(string json) => WriteRaw(json);

    private static void WriteRaw(string json)
    {
        Directory.CreateDirectory(AppData.Root);
        File.WriteAllText(Path.Combine(AppData.Root, FileName), json);
    }

    private static void ClearFile()
    {
        string path = Path.Combine(AppData.Root, FileName);
        if (File.Exists(path))
            File.Delete(path);
    }

    private static void DeleteFolder(string folder)
    {
        try
        {
            if (Directory.Exists(folder))
                Directory.Delete(folder, recursive: true);
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }
}
