using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class PositioningPage : Page
{
    // Index of "Drilling G-code" in the nail files: the only file that takes a feed rate.
    private const int DrillingGCodeIndex = 4;

    public PositioningPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        PrinterBox.ItemsSource = SampleData.Printers;
        OutputRadios.SelectionChanged += (sender, e) => UpdateOutput();
        NailFileRadios.SelectionChanged += (sender, e) => UpdateNailFile();
        UpdateOutput();
        UpdateNailFile();
        ShowOnly(OverviewPanel);
    }

    private void OpenTemplate_Click(object sender, RoutedEventArgs e) => ShowOnly(TemplatePanel);

    private void OpenNailFiles_Click(object sender, RoutedEventArgs e) => ShowOnly(NailFilesPanel);

    private void OpenAr_Click(object sender, RoutedEventArgs e) => ShowOnly(ArPanel);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowOnly(OverviewPanel);

    // One view at a time, as in a wizard: the chosen view replaces the overview.
    private void ShowOnly(FrameworkElement shown)
    {
        OverviewPanel.Visibility = Visibility.Collapsed;
        TemplatePanel.Visibility = Visibility.Collapsed;
        NailFilesPanel.Visibility = Visibility.Collapsed;
        ArPanel.Visibility = Visibility.Collapsed;
        shown.Visibility = Visibility.Visible;
    }

    // Printing needs a printer and the action says what it does; a PDF needs neither.
    private void UpdateOutput()
    {
        bool printing = OutputRadios.SelectedIndex == 1;
        PrinterBox.Visibility = printing ? Visibility.Visible : Visibility.Collapsed;
        TemplateButton.Content = printing ? "Print…" : "Export PDF…";
    }

    private void UpdateNailFile()
    {
        NailFeedBox.Visibility = NailFileRadios.SelectedIndex == DrillingGCodeIndex
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    // The placement session has its own window, which shows its own notices.
    private void StartSession_Click(object sender, RoutedEventArgs e)
    {
        new ArSessionWindow().Activate();
    }
}
