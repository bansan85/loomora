using Loomora.WinUI.Session;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SettingsPage : Page
{
    public SettingsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ShowUnavailable();
        // The registration is only read when the page is shown; it is written by the button alone.
        Loaded += (sender, e) => ShowRegistration();
    }

    // Voice and Language are disabled, with the reason of the one table. Their values are not stored.
    // The list of Features not available here holds one row per feature, in the table's order.
    private void ShowUnavailable()
    {
        ShowReason(LanguageCombo, LanguageReasonText, "settings.language");
        ShowReason(VoiceToggle, VoiceReasonText, "settings.voice");
        foreach (UnavailableFeature feature in Unavailable.All)
            UnavailableList.Items.Add(UnavailableRow(feature));
    }

    private static void ShowReason(Control option, TextBlock reasonText, string featureId)
    {
        string reason = Unavailable.Find(featureId)?.Reason ?? string.Empty;
        AutomationProperties.SetHelpText(option, reason);
        reasonText.Text = reason;
    }

    // Two cells per row: the location of the feature, then its reason.
    private static Grid UnavailableRow(UnavailableFeature feature)
    {
        var row = new Grid { ColumnSpacing = 16 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(2, GridUnitType.Star) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(3, GridUnitType.Star) });
        var location = new TextBlock
        {
            Text = feature.Location,
            FontWeight = FontWeights.SemiBold,
            TextWrapping = TextWrapping.Wrap,
        };
        var reason = new TextBlock { Text = feature.Reason, TextWrapping = TextWrapping.Wrap };
        Grid.SetColumn(reason, 1);
        row.Children.Add(location);
        row.Children.Add(reason);
        return row;
    }

    private void ShowRegistration()
    {
        RegistrationText.Text = FileAssociation.Describe(FileAssociation.Check());
    }

    // The explicit command: writes the per-user registration, then says whether the files are registered.
    private void RegisterFiles_Click(object sender, RoutedEventArgs e)
    {
        string? error = FileAssociation.Register();
        ShowRegistration();
        if (error != null)
            Notice.Error("Registration of .loomora files", error, "No other setting was changed.",
                         "Try again, or ask the administrator of this computer.");
        else
            ShellWindow.Current?.Notify("The .loomora files are registered for the current user.");
    }

    // Index 0 follows Windows (default), 1 light, 2 dark. Applies to the main window at once.
    private void ThemeChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        ElementTheme theme = ((RadioButtons)sender).SelectedIndex switch
        {
            1 => ElementTheme.Light,
            2 => ElementTheme.Dark,
            _ => ElementTheme.Default,
        };
        ShellWindow.Current?.ApplyTheme(theme);
    }
}
