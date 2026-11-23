// The compute parameters of the project (ADR 0025): the extension entry x-loomora/jobs.json. It is read from
// the staged copy this class keeps while an editor is open (the editor cannot read an entry back), else from
// the reader, and written through loomora_editor_set_extension after loomora_jobs_validate has checked and
// normalised it against the items of the editor. A member this class does not edit is kept as it is. This
// file handles the weaving strategy (compute_path.strategy, saved by the Spools page) and the network mode
// (network.mode, saved by the Network page); the other pages that save their own part of the entry go through
// the same read, validate and set steps.
// Source: docs/implementation/adr/0025-compute-parameters-extension-entry.md, tasks.md T065.
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

internal static partial class JobsEntry
{
    // The entry of the project and the two weaving strategies (the closed list of compute_path.strategy).
    internal const string EntryName = "x-loomora/jobs.json";
    internal const string Sequential = "sequential";
    internal const string Interleaved = "interleaved";
    // The network mode: "local" is the only one the project accepts (network.mode, ADR 0025).
    internal const string LocalNetwork = "local";

    // compute_path has no optional member: a project that never saved a compute page gets these values (the
    // defaults of the compute page) for the members the person did not choose, so that the entry is valid.
    private static readonly (string Member, Func<JsonNode> Value)[] PathDefaults =
    {
        ("mode", () => "greedy"),
        ("fill_pattern", () => "none"),
        ("nail_count", () => 200),
        ("line_count", () => 3000),
        ("transparency", () => 1),
        ("string_diameter_mm", () => 0.3),
        ("contrast", () => 0),
        ("resolution", () => "standard"),
        ("engine", () => "auto"),
    };

    // The entry staged by this session for the editor it was staged on; forgotten when the editor changes.
    private static nint stagedEditor;
    private static string? stagedText;
    private static ProjectSession? watched;

    [LibraryImport("loomora", EntryPoint = "loomora_jobs_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static unsafe partial long ValidateRaw([MarshalAs(UnmanagedType.LPUTF8Str)] string json, nint editor,
                                            byte* buffer, nuint capacity, out nint report);

    // The weaving strategy of the project: "sequential" or "interleaved" ("sequential" when none is saved).
    public static string Strategy(ProjectSession session)
    {
        try
        {
            if (Parse(CurrentText(session)) is JsonObject root && root["compute_path"] is JsonObject path &&
                path["strategy"] is JsonValue value && value.TryGetValue(out string? strategy) &&
                strategy == Interleaved)
                return Interleaved;
        }
        catch (JsonException)
        {
            // an unreadable entry is shown as the default
        }
        return Sequential;
    }

    // Saves the weaving strategy (one of the two tokens above) in compute_path.strategy. Creates the editor
    // first when needed; a light project is refused with its reason. `problem` is the reason of a refusal by
    // the validation (the field and why), which is more exact than the status code, or null.
    public static async Task<(SessionResult Result, string? Problem)> SetStrategyAsync(ProjectSession session,
                                                                                         string strategy)
    {
        Watch(session);
        string? problem = null;
        SessionResult result = await session.EditAsync(editor =>
        {
            JsonObject root;
            try
            {
                root = Parse(CurrentText(session)) as JsonObject ?? new JsonObject();
            }
            catch (JsonException)
            {
                problem = "The saved compute parameters cannot be read.";
                return Native.ErrInvalidItem;
            }
            Merge(root, strategy);
            return Store(editor, root.ToJsonString(), out problem);
        });
        return (result, problem);
    }

    // The network mode of the project ("local", the only one accepted), or null when the entry does not hold one yet.
    public static string? NetworkMode(ProjectSession session)
    {
        try
        {
            if (Parse(CurrentText(session)) is JsonObject root && root["network"] is JsonObject network &&
                network["mode"] is JsonValue value && value.TryGetValue(out string? mode))
                return mode;
        }
        catch (JsonException)
        {
            // an unreadable entry holds no network mode
        }
        return null;
    }

    // Saves the network mode in network.mode (only "local" is accepted, ADR 0025); the other members of network are
    // kept. The same steps as SetStrategyAsync.
    public static async Task<(SessionResult Result, string? Problem)> SetNetworkModeAsync(ProjectSession session,
                                                                                          string mode)
    {
        Watch(session);
        string? problem = null;
        SessionResult result = await session.EditAsync(editor =>
        {
            JsonObject root;
            try
            {
                root = Parse(CurrentText(session)) as JsonObject ?? new JsonObject();
            }
            catch (JsonException)
            {
                problem = "The saved parameters of the project (" + EntryName + ") cannot be read.";
                return Native.ErrInvalidItem;
            }
            root["version"] = 1;
            if (root["network"] is JsonObject network)
                network["mode"] = mode;
            else
                root["network"] = new JsonObject { ["mode"] = mode };
            return Store(editor, root.ToJsonString(), out problem);
        });
        return (result, problem);
    }

    // Makes the compute_path object complete and sets its strategy; "version" is 1 as ADR 0025 requires.
    private static void Merge(JsonObject root, string strategy)
    {
        root["version"] = 1;
        JsonObject path = root["compute_path"] as JsonObject ?? new JsonObject();
        foreach ((string member, Func<JsonNode> value) in PathDefaults)
            if (!path.ContainsKey(member))
                path[member] = value();
        path["strategy"] = strategy;
        root["compute_path"] = path;
    }

    // Validates and normalises `text` against the editor, then sets it as the entry. Returns the status.
    private static unsafe int Store(nint editor, string text, out string? problem)
    {
        problem = null;
        long needed = ValidateRaw(text, editor, null, 0, out nint report);
        if (needed < 0)
        {
            problem = FirstError(report);
            Native.ReportFree(report);
            return (int)needed;
        }
        Native.ReportFree(report);
        byte[] normalised = new byte[needed];
        long written;
        fixed (byte* pointer = normalised.Length > 0 ? normalised : new byte[1])
        {
            written = ValidateRaw(text, editor, pointer, (nuint)normalised.Length, out report);
            Native.ReportFree(report);
        }
        if (written != needed)
            return Native.ErrInvalidItem;
        int rc;
        fixed (byte* pointer = normalised.Length > 0 ? normalised : new byte[1])
            rc = Native.EditorSetExtension(editor, EntryName, pointer, (nuint)normalised.Length);
        if (rc == 0)
        {
            stagedEditor = editor;
            stagedText = Encoding.UTF8.GetString(normalised);
        }
        return rc;
    }

    // The message of the first error of a report (the field and why), or null.
    private static unsafe string? FirstError(nint report)
    {
        if (report == 0)
            return null;
        long count = Native.ReportCount(report);
        for (long i = 0; i < count; i++)
        {
            if (Native.ReportIssue(report, (nuint)i, out int severity, out _, out _) != 0 || severity != 2)
                continue;
            long length = Native.ReportText(report, (nuint)i, 3, null, 0);
            if (length <= 0)
                continue;
            byte[] bytes = new byte[length];
            fixed (byte* pointer = bytes)
                if (Native.ReportText(report, (nuint)i, 3, pointer, (nuint)bytes.Length) == length)
                    return Encoding.UTF8.GetString(bytes);
        }
        return null;
    }

    // The text of the entry as the project holds it now, or null when there is none.
    private static unsafe string? CurrentText(ProjectSession session)
    {
        if (session.EditorHandle != 0 && session.EditorHandle == stagedEditor && stagedText != null)
            return stagedText;
        nint reader = session.ReaderHandle;
        if (reader == 0)
            return null;
        lock (BlockSources.ReaderLock)
        {
            long size = Native.ProjectEntrySize(reader, EntryName);
            if (size <= 0)
                return null;
            byte[] bytes = new byte[size];
            fixed (byte* pointer = bytes)
                if (Native.ProjectReadEntry(reader, EntryName, 0, pointer, (nuint)bytes.Length) != size)
                    return null;
            return Encoding.UTF8.GetString(bytes);
        }
    }

    private static JsonNode? Parse(string? text) => text == null ? null : JsonNode.Parse(text);

    // The staged copy belongs to one editor: it is dropped as soon as the session has another one, or none.
    private static void Watch(ProjectSession session)
    {
        if (ReferenceEquals(watched, session))
            return;
        watched = session;
        session.Changed += (sender, e) =>
        {
            if (session.EditorHandle != stagedEditor)
            {
                stagedEditor = 0;
                stagedText = null;
            }
        };
    }
}
