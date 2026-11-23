using Loomora.WinUI.Session;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SettingsPage : Page
{
    // True while the controls are set from the settings, so that their events do not change them (also while XAML loads,
    // when the first radio button of a group is selected).
    private bool _loading = true;

    public SettingsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        ShowUnavailable();
        // The registration is only read when the page is shown; it is written by the button alone. The settings are read
        // when the page is shown too: they may have been changed on another page (the workshop pulse switch).
        Loaded += (sender, e) =>
        {
            ShowRegistration();
            ShowSettings();
        };
    }

    // Sets the controls from the settings in use (Settings.Current).
    private void ShowSettings()
    {
        _loading = true;
        try
        {
            ThemeGroup.SelectedIndex = ThemeIndex(Settings.Current.Theme);
            WindingGroup.SelectedIndex = WindingIndex(Settings.Current.Winding);
            PaceBeepToggle.IsOn = Settings.Current.PaceBeep;
            VisualPulseToggle.IsOn = Settings.Current.VisualPulse;
        }
        finally
        {
            _loading = false;
        }
    }

    // The radio index of a theme token: 0 follows Windows (default), 1 light, 2 dark.
    private static int ThemeIndex(string token) => token switch
    {
        "light" => 1,
        "dark" => 2,
        _ => 0,
    };

    private static string ThemeToken(int index) => index switch
    {
        1 => "light",
        2 => "dark",
        _ => "system",
    };

    // The radio index of a winding token: 0 relative to travel (default), 1 dial, 2 technical CW / CCW.
    private static int WindingIndex(string token) => token switch
    {
        "dial" => 1,
        "technical" => 2,
        _ => 0,
    };

    private static string WindingToken(int index) => index switch
    {
        1 => "dial",
        2 => "technical",
        _ => "travel",
    };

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
        // The name of the row for a screen reader: the location and the reason, read as one.
        AutomationProperties.SetName(row, feature.Location + ". " + feature.Reason);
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

    // The theme is saved at once, and applied to every open window at once.
    private void ThemeChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        string token = ThemeToken(((RadioButtons)sender).SelectedIndex);
        Settings.Current.SetTheme(token);
        ShellWindow.SaveSettings();
        ShellWindow.Current?.ApplyTheme(ShellWindow.ThemeOf(token));
    }

    // The winding convention is saved at once; the workshop reads it at each step it describes.
    private void WindingChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        Settings.Current.SetWinding(WindingToken(((RadioButtons)sender).SelectedIndex));
        ShellWindow.SaveSettings();
    }

    // The pace beep is saved at once. It is read by the workshop only when a sound call exists (none yet).
    private void PaceBeepToggle_Toggled(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        Settings.Current.SetPaceBeep(PaceBeepToggle.IsOn);
        ShellWindow.SaveSettings();
    }

    // The visual pulse is saved at once; the workshop flashes its current nail on each step when it is on.
    private void VisualPulseToggle_Toggled(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        Settings.Current.SetVisualPulse(VisualPulseToggle.IsOn);
        ShellWindow.SaveSettings();
    }
}
