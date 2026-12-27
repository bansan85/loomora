// The nail plan of the Nail positioning page (spec 013, FR-002 to FR-004 and FR-018, User Stories 1 to 4): the PDF of the
// nails of the layout the page exports from, at actual size, on the outline of its nailing area. The nails, their labels and the
// nailing area are read from the saved layout (StringStage.ReadNailsAsync, ProjectSession.StoredNailLabels and
// ProjectSession.NailingAreaShapeJsonAsync), and the session writes the file (ProjectSession.ExportNailingAreaPlanAsync). The page holds
// the state of the command and its texts only.
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class PositioningPage
{
    private const string PlanHelp = "Exports the nail plan of the layout chosen above.";
    private const string NoNailsHelp = "The layout chosen above has no nail to draw on the plan.";
    private const string PlanUnreadable = "The nails or the nailing area of the layout cannot be read, so no plan can be drawn.";
    private const string PlanCancelled = "Export of the nail plan cancelled. No file is written, the project is unchanged.";
    private const string PlanNoFileWritten = "No file was written: the project is unchanged.";

    // The index of A3 in PlanPaperBox (A4 is 0). The overlap and the margin of the tiles, in millimetres.
    private const int PlanA3Index = 1;
    private const double PlanOverlapMm = 10;
    private const double PlanMarginMm = 5;

    private async void ExportPlanButton_Click(object sender, RoutedEventArgs e) => await ExportPlanAsync();

    // Picks the file, then writes the plan of the layout the page exports from. The status line gives the outcome. A refusal
    // or a failure gives its reason, what stayed unchanged and the next step. A cancel is not an error, so it is polite.
    private async Task ExportPlanAsync()
    {
        NailSource? source = _source;
        string? reason = NailExports.Reason(Session, source);
        if (reason != null || source == null)
        {
            ShowPlanStatus("Export of the nail plan is not available. " + reason, AutomationLiveSetting.Assertive);
            return;
        }
        NailingAreaPlan? plan = await PlanOfAsync(source.Layout);
        if (plan == null)
        {
            ShowPlanStatus(PlanUnreadable, AutomationLiveSetting.Assertive);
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
        _busy = true;
        ApplyState();
        try
        {
            ShowPlanStatus("Exporting the nail plan to " + name + ".", AutomationLiveSetting.Polite);
            SessionResult result = await Session.ExportNailingAreaPlanAsync(path, source, plan, PlanSettings());
            if (result.Succeeded)
                ShowPlanStatus("Nail plan exported to " + name + ".", AutomationLiveSetting.Polite);
            else if (result.Cancelled)
                ShowPlanStatus(PlanCancelled, AutomationLiveSetting.Polite);
            else
                ShowPlanStatus(Notice.ErrorText("Export of the nail plan to " + name, result.Reason, UnchangedOf(result),
                                                NailExports.NextStep(result.Code)), AutomationLiveSetting.Assertive);
        }
        finally
        {
            _busy = false;
            ApplyState();
        }
    }

    // The plan of a layout: its stored nails with their labels, and the outline of its nailing area under the name of the layout.
    // Null when the nails or the nailing area cannot be read.
    private async Task<NailingAreaPlan?> PlanOfAsync(uint layout)
    {
        List<LayoutNailMm>? nails = await StringStage.ReadNailsAsync(Session, layout);
        string? shape = await Session.NailingAreaShapeJsonAsync(layout);
        if (nails == null || shape == null)
            return null;
        IReadOnlyList<string?> labels = Session.StoredNailLabels(layout, nails.Select(nail => (uint)nail.Id).ToList());
        string name = TwoDimensionalLayouts().FirstOrDefault(candidate => candidate.Id == layout)?.Name ?? string.Empty;
        return new NailingAreaPlan(nails, labels, shape, name);
    }

    // The paper of the export settings, with the overlap and the margin of the plan.
    private TemplateSettings PlanSettings() =>
        new TemplateSettings(_export.NailPlanPaper == ExportPaper.A3, PlanOverlapMm, PlanMarginMm);

    // Stores the paper of the nail plan as the box shows it.
    private void SetPlanPaper()
    {
        if (!_showingExport)
            ChangeExport(settings => settings with
            {
                NailPlanPaper = PlanPaperBox.SelectedIndex == PlanA3Index ? ExportPaper.A3 : ExportPaper.A4,
            });
    }

    // Shows the outcome in the status line. Its live setting gives the priority of the announcement (FR-018).
    private void ShowPlanStatus(string text, AutomationLiveSetting setting)
    {
        AutomationProperties.SetLiveSetting(ExportPlanStatusText, setting);
        ExportPlanStatusText.Text = text;
    }

    // What stayed unchanged, as the session gives it. The plain text stands in when the session gives none, so an error always says it.
    private static string UnchangedOf(SessionResult result) =>
        result.Unchanged.Length == 0 ? PlanNoFileWritten : result.Unchanged;
}
