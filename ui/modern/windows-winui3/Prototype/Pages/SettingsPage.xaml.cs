using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SettingsPage : Page
{
    public SettingsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        // The registration is only read when the page is shown; it is written by the button alone.
        Loaded += (sender, e) => ShowRegistration();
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
