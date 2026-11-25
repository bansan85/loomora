// The shared read-only behaviour (FR-005): a light project cannot be edited, so every editing control
// of every page is disabled, never hidden, and carries the reason as its help text for assistive
// technology. The rule itself (light means read-only, and the words of the reason) is the session's
// (ProjectSession.IsReadOnly, ProjectSession.ReadOnlyReason, from LOOMORA_ERR_READ_ONLY_PROJECT); this
// file only applies it to a control, so each page does it the same way. A page calls Apply for its
// editing controls whenever the session changes (ProjectState.Changed), in the task that binds it.
// Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md ("every page is read-only when the
// project is light"), research.md D4.
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

internal static class ReadOnly
{
    // Why the open project cannot be edited; null when it can (or when there is no project).
    public static string? Reason(ProjectSession session) => session.ReadOnlyReason;

    // Applies the read-only state to one editing control: disabled with the reason as help text while
    // the project is read-only; otherwise enabled when `otherwiseEnabled` (the page's own condition,
    // for example "nothing to save") with `normalHelp` as help text. Returns the reason shown, or null.
    public static string? Apply(Control control, ProjectSession session, string normalHelp = "",
                                bool otherwiseEnabled = true)
    {
        string? reason = Reason(session);
        control.IsEnabled = reason == null && otherwiseEnabled;
        AutomationProperties.SetHelpText(control, reason ?? normalHelp);
        return reason;
    }
}
