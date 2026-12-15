// The nail plan export of the Nails page (spec 013, FR-002 to FR-004 and FR-018, User Stories 1 to 4): the command that writes the
// nails of the last Generate nails to a PDF plan. The session builds the shape of the zone and writes the file
// (ProjectSession.ExportZonePlanAsync). The page holds the state of the command and its texts only.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    private const string GenerateFirstReason = "Generate the nails first.";
    private const string OutOfDateReason = "The nails are out of date. Generate them again.";
    private const string PlanCancelled = "Export of the nail plan cancelled. No file is written, the project is unchanged.";
    private const string PlanNoFileWritten = "No file was written: the project is unchanged.";

    // The index of A3 in PlanPaperBox (A4 is 0). The overlap and the margin of the tiles, in millimetres.
    private const int PlanA3Index = 1;
    private const double PlanOverlapMm = 10;
    private const double PlanMarginMm = 5;

    private async void ExportPlan_Click(object sender, RoutedEventArgs e) => await ExportPlanAsync();

    // The reason the plan cannot be exported, or null when it can: the nails of a run must exist and match the values shown.
    private string? PlanReason()
    {
        if (_runNails == null)
            return GenerateFirstReason;
        return _generated ? null : OutOfDateReason;
    }

    // Enables the command when the plan can be exported. Otherwise the reason is shown beside it and is its help text (SC-004).
    private void ApplyExportPlanState()
    {
        string? reason = PlanReason();
        ExportPlanButton.IsEnabled = !_busy && reason == null;
        AutomationProperties.SetHelpText(ExportPlanButton, reason ?? string.Empty);
        ExportPlanReasonText.Text = reason ?? string.Empty;
    }

    // Picks the file, then writes the plan of the last run. The status line gives the outcome. A refusal or a failure gives its
    // reason, what stayed unchanged and the next step. A cancel is not an error, so it is polite.
    private async Task ExportPlanAsync()
    {
        if (MatchingRunNails is not { } nails)
            return;
        if (ChosenFrame is not { } support)
        {
            ShowPlanStatus(NoSupport, AutomationLiveSetting.Assertive);
            return;
        }
        string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(Session.Title) + "-nail-plan",
                                                       "PDF document", ".pdf");
        if (path == null)
        {
            ShowPlanStatus(PlanCancelled, AutomationLiveSetting.Polite);
            return;
        }
        string name = "\"" + System.IO.Path.GetFileName(path) + "\"";
        SetBusy(true);
        try
        {
            ShowPlanStatus("Exporting the nail plan to " + name + ".", AutomationLiveSetting.Polite);
            SessionResult result = await Session.ExportZonePlanAsync(path, nails, LabelsOf(nails), PlanZoneOf(support), PlanSettings(),
                                                                     _lifetime.Token);
            if (result.Succeeded)
                ShowPlanStatus("Nail plan exported to " + name + ".", AutomationLiveSetting.Polite);
            else if (result.Cancelled)
                ShowPlanStatus(PlanCancelled, AutomationLiveSetting.Polite);
            else
                ShowPlanStatus(Notice.ErrorText("Export of the nail plan to " + name, result.Reason, UnchangedOf(result),
                                                NailExports.NextStep(result.Code)), AutomationLiveSetting.Assertive);
        }
        catch (OperationCanceledException)
        {
            // The page was left during the export.
            ShowPlanStatus(PlanCancelled, AutomationLiveSetting.Polite);
        }
        finally
        {
            SetBusy(false);
        }
    }

    // The label of each nail of the run, in the same order: the label of a stored zone, or null for a nail with no label. A
    // picture-dependent fill stores no nails, so each of its entries is null.
    private IReadOnlyList<string?> LabelsOf(IReadOnlyList<LayoutNailMm> nails)
    {
        if (_zoneId is not int zone || IsDependentFill(_fill))
            return nails.Select(_ => (string?)null).ToList();
        return Session.StoredNailLabels((uint)zone, nails.Select(nail => (uint)nail.Id).ToList());
    }

    // The zone of the plan: the zone of the Zone tab, under the name of the stored zone when there is one.
    private ZoneDraft PlanZoneOf(FrameInfo support) => ZoneDraftOf(support) with { Name = StoredZone?.Name ?? _zoneName };

    // The paper the person chose, with the overlap and the margin of the plan.
    private TemplateSettings PlanSettings() =>
        new TemplateSettings(PlanPaperBox.SelectedIndex == PlanA3Index, PlanOverlapMm, PlanMarginMm);

    // Shows the outcome in the status line. Its live setting gives the priority of the announcement (FR-018).
    private void ShowPlanStatus(string text, AutomationLiveSetting setting)
    {
        AutomationProperties.SetLiveSetting(ExportPlanStatusText, setting);
        ExportPlanStatusText.Text = text;
    }

    // What stayed unchanged, as the session gives it. The plain text stands in when the session gives none, so an error always says it.
    private static string UnchangedOf(SessionResult result) =>
        result.Unchanged.Length == 0 ? PlanNoFileWritten : result.Unchanged;

    private static nint Handle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
}
