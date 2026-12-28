// The graphics card report of the path computation (spec 009, contracts/c-api-path-gpu.md). The Compute path page calls
// Check once when it opens. The native call runs on a worker thread, and the answer is cached for the application. The page
// reads Checked, Usable, Adapter and Reason. The JSON layout stays hidden here, and the native call and its API version rule
// stay hidden in PathComputationSession. Check and the properties are used on the UI thread only.
using System;
using System.ComponentModel;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

// The answer of the capability report: whether the GPU engine can be used, its adapter, and the reason when it cannot.
internal sealed record GpuAnswer(bool Usable, string Adapter, string Reason);

// The cached answer of loomora_path_gpu_info. Usable, Adapter and Reason are valid once Checked is true.
internal sealed class GpuInfo : INotifyPropertyChanged
{
    private const string NoGpuEngineReason = "This build has no GPU engine.";
    private const string UnreadableReason = "The graphics card report could not be read.";

    // The one answer of the application, shared by the pages that offer the GPU engine.
    public static GpuInfo Shared { get; } = new GpuInfo();

    private SynchronizationContext? _ui;
    private bool _asked;

    public event PropertyChangedEventHandler? PropertyChanged;

    // False until the answer arrives: the page shows "Checking the graphics card..." until then.
    public bool Checked { get; private set; }

    // Whether the GPU engine can run on this machine. False until the answer arrives.
    public bool Usable { get; private set; }

    // The adapter name, empty when there is none.
    public string Adapter { get; private set; } = string.Empty;

    // Why the GPU engine cannot run, empty when it can.
    public string Reason { get; private set; } = string.Empty;

    // The "gpu_adapter" a path request names: null for the system GPU, "software" after PresetSoftware.
    public string? RequestAdapter { get; private set; }

    // Asks the library once, on a worker thread. Later calls do nothing: the answer stays cached. Called on the UI thread.
    public void Check()
    {
        if (_asked)
            return;
        _asked = true;
        _ui = SynchronizationContext.Current;
        _ = Task.Run(() => Deliver(ReadAnswer()));
    }

    // Replaces the cached answer and skips the library check. Called on the UI thread before the page reads the report.
    // The test runner is the only caller (UiTest/GpuReportSeam.cs).
    internal void Preset(GpuAnswer answer)
    {
        _asked = true;
        Apply(answer);
    }

    // Like Preset, with a usable report of the software adapter (WARP), which the path requests then name. The test
    // runner is the only caller (UiTest/GpuReportSeam.cs).
    internal void PresetSoftware(string adapter)
    {
        RequestAdapter = "software";
        Preset(new GpuAnswer(true, adapter, string.Empty));
    }

    // Worker thread. A library without the GPU functions (API version 1) gives the "no GPU engine" answer without calling
    // them. A library that cannot be loaded, or lacks an entry point, gives an answer that carries the error text.
    private static GpuAnswer ReadAnswer()
    {
        try
        {
            if (!PathComputationSession.HasGpuFunctions)
                return Unusable(NoGpuEngineReason);
            string? json = ReadReport();
            return json == null ? Unusable("The graphics card could not be checked.") : Parse(json);
        }
        catch (Exception error) when (error is DllNotFoundException or EntryPointNotFoundException)
        {
            return Unusable("The graphics card could not be checked: " + error.Message);
        }
    }

    // The capability report of contracts/c-api-path-gpu.md: a JSON object with the members usable, adapter and reason.
    // Text that is not such an object gives an unusable answer that says so.
    internal static GpuAnswer Parse(string json)
    {
        JsonObject? report;
        try
        {
            report = JsonNode.Parse(json) as JsonObject;
        }
        catch (JsonException)
        {
            return Unusable(UnreadableReason);
        }
        if (report == null)
            return Unusable(UnreadableReason);
        bool usable = report["usable"] is JsonValue flag && flag.TryGetValue(out bool value) && value;
        return new GpuAnswer(usable, Member(report, "adapter"), Member(report, "reason"));
    }

    // A text member of the report, empty when it is missing or is not text.
    private static string Member(JsonObject report, string name) =>
        report[name] is JsonValue value && value.TryGetValue(out string? text) ? text ?? string.Empty : string.Empty;

    // The report as JSON text. The refresh flag is 0: the library returns its cached report. Null when it cannot be written.
    private static unsafe string? ReadReport() =>
        PathComputationSession.ReadText((buffer, capacity) => Native.PathGpuInfo(0, buffer, capacity));

    private static GpuAnswer Unusable(string reason) => new GpuAnswer(false, string.Empty, reason);

    // Worker thread. The answer reaches the UI thread, where the properties change.
    private void Deliver(GpuAnswer answer)
    {
        if (_ui != null)
            _ui.Post(_ => Apply(answer), null);
        else
            Apply(answer);
    }

    private void Apply(GpuAnswer answer)
    {
        Usable = answer.Usable;
        Adapter = answer.Adapter;
        Reason = answer.Reason;
        Checked = true;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(string.Empty));
    }
}
