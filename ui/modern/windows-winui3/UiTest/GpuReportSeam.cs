// TEST-ONLY seam of the --ui-test mode, asked for by the "gpu_report" key at the top level of a scenario. Before the
// first step, the shared GPU report is replaced, so the String tab reads it instead of asking the library:
// - "unusable": the machine has no usable graphics card.
// - "software": the GPU engine is usable and runs on WARP, the software adapter of the system (spec 009, research D9),
//   so a scenario of the GPU engine runs on a machine without a graphics card.
// The product code reads no test flag.
using System.Text.Json;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.UiTest;

internal static class GpuReportSeam
{
    private const string Key = "gpu_report";
    private const string Unusable = "unusable";
    private const string Software = "software";
    private const string SoftwareAdapterName = "Microsoft Basic Render Driver";
    private const string UnusableReason = "Test scenario: the graphics card report is replaced by an unusable one.";

    // Null when the key is missing or has a known value, else the usage error to print.
    internal static string? Validate(JsonElement root)
    {
        if (!root.TryGetProperty(Key, out JsonElement value))
            return null;
        return value.ValueKind == JsonValueKind.String && value.GetString() is Unusable or Software
            ? null
            : "\"" + Key + "\" must be \"" + Unusable + "\" or \"" + Software + "\"";
    }

    // Installs the report the scenario asks for. Precondition: Validate accepted root. Called on the UI thread before
    // the first step.
    internal static void InstallIfAsked(JsonElement root)
    {
        if (!root.TryGetProperty(Key, out JsonElement value))
            return;
        if (value.GetString() == Software)
            GpuInfo.Shared.PresetSoftware(SoftwareAdapterName);
        else
            GpuInfo.Shared.Preset(new GpuAnswer(false, string.Empty, UnusableReason));
    }
}
