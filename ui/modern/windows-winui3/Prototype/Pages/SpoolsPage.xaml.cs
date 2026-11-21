using System;
using System.Collections.ObjectModel;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SpoolsPage : Page
{
    // Colour of a new spool, and the defaults of a new spool.
    private const string DefaultHex = "#1E1E1E";
    private const double DefaultDiameter = 0.3;
    private const int DefaultLength = 120;

    // The spools of this page, for the session only: SampleData holds read-only samples.
    private readonly ObservableCollection<SpoolRow> _spools = new ObservableCollection<SpoolRow>(SampleData.Spools);

    // The spool being edited, or null for a new one.
    private SpoolRow? _editing;

    // The colour of the editor, as "#RRGGBB".
    private string _hex = DefaultHex;

    public SpoolsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        SpoolList.ItemsSource = _spools;
        SpoolList.SelectionChanged += (sender, e) => RemoveSpoolButton.IsEnabled = SpoolList.SelectedItem != null;
        ShowList();
    }

    private void SpoolList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is SpoolRow spool)
            OpenEditor(spool);
    }

    private void AddSpool_Click(object sender, RoutedEventArgs e) => OpenEditor(null);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // Fills the editor with the spool, or with a new 0.3 mm black spool.
    private void OpenEditor(SpoolRow? spool)
    {
        _editing = spool;
        EditorTitle.Text = spool?.Name ?? "New spool";
        NameBox.Text = spool?.Name ?? "New spool";
        SetColour(spool?.Hex ?? DefaultHex);
        DiameterBox.Value = spool?.Diameter ?? DefaultDiameter;
        LengthBox.Value = spool?.LengthM ?? DefaultLength;
        SaveButton.Content = spool == null ? "Add spool" : "Save spool";
        ShowEditor();
    }

    // The list is the first view; the editor replaces it, with its bar fixed under the title.
    private void ShowList()
    {
        EditorBar.Visibility = Visibility.Collapsed;
        ListPanel.Visibility = Visibility.Visible;
        EditorPanel.Visibility = Visibility.Collapsed;
    }

    private void ShowEditor()
    {
        EditorBar.Visibility = Visibility.Visible;
        ListPanel.Visibility = Visibility.Collapsed;
        EditorPanel.Visibility = Visibility.Visible;
    }

    // Shows the colour in the button and in the spool preview.
    private void SetColour(string hex)
    {
        _hex = hex;
        ColourSwatch.Background = Swatch.Of(hex);
        ColourHex.Text = hex;
        SpoolPreview.Thread = Swatch.Of(hex);
    }

    // Opens the colour picker: spectrum, HEX and RGB inputs, no alpha. OK sets the colour of the spool.
    private async void Colour_Click(object sender, RoutedEventArgs e)
    {
        ColorPicker picker = new ColorPicker
        {
            Color = FromHex(_hex),
            IsColorSpectrumVisible = true,
            IsColorSliderVisible = true,
            IsColorPreviewVisible = true,
            IsColorChannelTextInputVisible = true,
            IsHexInputVisible = true,
            IsAlphaEnabled = false,
            IsAlphaSliderVisible = false,
            IsAlphaTextInputVisible = false,
        };
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Title = "Colour",
            Content = picker,
            PrimaryButtonText = "OK",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        if (await dialog.ShowAsync() == ContentDialogResult.Primary)
            SetColour(ToHex(picker.Color));
    }

    // Saves the editor into the list (session only) and marks the project as changed.
    private void SaveSpool_Click(object sender, RoutedEventArgs e)
    {
        string name = string.IsNullOrWhiteSpace(NameBox.Text) ? "Spool" : NameBox.Text.Trim();
        double diameter = double.IsNaN(DiameterBox.Value) ? DefaultDiameter : DiameterBox.Value;
        int length = double.IsNaN(LengthBox.Value) ? DefaultLength : (int)LengthBox.Value;
        SpoolRow saved = new SpoolRow(name, _hex, _hex, diameter, length);

        if (_editing == null)
        {
            _spools.Add(saved);
        }
        else
        {
            int index = _spools.IndexOf(_editing);
            if (index >= 0)
                _spools[index] = saved;
        }

        ProjectState.MarkDirty();
        ShowList();
    }

    // Removes the spool selected in the list, after the confirmation of the results that use it.
    private async void RemoveSpool_Click(object sender, RoutedEventArgs e)
    {
        if (SpoolList.SelectedItem is not SpoolRow spool)
            return;

        bool accepted = await ProjectState.ConfirmDependentResultsAsync(XamlRoot,
            "Remove \"" + spool.Name + "\"", ResultsUsingSpool(spool));
        if (!accepted)
            return;

        _spools.Remove(spool);
        ProjectState.MarkDirty();
    }

    // SampleData links no result to a spool, so no computed result uses it yet.
    private static int ResultsUsingSpool(SpoolRow spool) => 0;

    private static string ToHex(Windows.UI.Color color) => "#" + color.R.ToString("X2") + color.G.ToString("X2") + color.B.ToString("X2");

    private static Windows.UI.Color FromHex(string hex)
    {
        int value = Convert.ToInt32(hex.TrimStart('#'), 16);
        return Windows.UI.Color.FromArgb(255, (byte)(value >> 16), (byte)(value >> 8), (byte)value);
    }
}
