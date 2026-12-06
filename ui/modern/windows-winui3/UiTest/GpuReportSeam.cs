// TEST-ONLY seam of the --ui-test mode. A scenario that has `"gpu_report": "unusable"` at its top level runs as if the
// machine had no usable graphics card: before the first step, the shared GPU report is replaced by an unusable one, so
// the Compute path page reads it instead of asking the library. The product code reads no test flag.
using System.Text.Json;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.UiTest;

internal static class GpuReportSeam
{
    private const string Key = "gpu_report";
    private const string Unusable = "unusable";
    private const string UnusableReason = "Test scenario: the graphics card report is replaced by an unusable one.";

    // Null when the key is missing or has the only known value, else the usage error to print.
    internal static string? Validate(JsonElement root)
    {
        if (!root.TryGetProperty(Key, out JsonElement value))
            return null;
        return value.ValueKind == JsonValueKind.String && value.GetString() == Unusable
            ? null
            : "\"" + Key + "\" must be \"" + Unusable + "\"";
    }

    // Installs the unusable report when the scenario asks for it. Called on the UI thread before the first step.
    internal static void InstallIfAsked(JsonElement root)
    {
        if (root.TryGetProperty(Key, out _))
            GpuInfo.Shared.Preset(new GpuAnswer(false, string.Empty, UnusableReason));
    }
}
