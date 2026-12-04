// The list of the compositions, the first view of the Composition tab (CompositionPage.xaml). A row shows the name of its
// composition; its "..." menu holds Edit… (the editor of the composition) and Remove (RemoveAsync, CompositionPage.xaml.cs).
// + opens the editor on a new composition, and Back returns here. A click on a row does nothing.
using System.Globalization;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class CompositionPage
{
    // The ids of the row menu, created in code (tests/ui/automation-ids.md, Composition).
    private const string EditMenuId = "composition.edit-menu-item";
    private const string RemoveMenuId = "composition.remove-menu-item";

    // True while the editor replaces the list: Edit… of a row, or +.
    private bool _editorOpen;

    private void ShowCompositions()
    {
        CompositionList.ItemsSource = _compositions
            .Select(composition => new CompositionRow(composition, Session.ReadOnlyReason))
            .ToList();
        CompositionEmptyText.Visibility = _compositions.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void CompositionActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: CompositionRow row } anchor)
            ShowMenu(anchor, row);
    }

    // Opens the menu of a row: Edit… and Remove. Nothing opens while the row's button is disabled (a light project).
    private void ShowMenu(FrameworkElement anchor, CompositionRow row)
    {
        if (!row.CanEdit)
            return;
        var edit = new MenuFlyoutItem { Text = "Edit…" };
        AutomationProperties.SetAutomationId(edit, EditMenuId);
        AutomationProperties.SetName(edit, "Edit");
        edit.Click += async (sender, args) => await OpenAsync(row.Composition);
        var remove = new MenuFlyoutItem { Text = "Remove" };
        AutomationProperties.SetAutomationId(remove, RemoveMenuId);
        AutomationProperties.SetName(remove, "Remove");
        remove.Click += async (sender, args) => await RemoveAsync(row.Composition);

        // Below the button, its right edge aligned with it: the default placement opens the menu above the button.
        var flyout = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        flyout.Items.Add(edit);
        flyout.Items.Add(remove);
        flyout.ShowAt(anchor);
    }

    private void AddComposition_Click(object sender, RoutedEventArgs e) => OpenNew();

    private void Back_Click(object sender, RoutedEventArgs e) => ShowList();

    // The list is the view of the page; Back leaves the editor without saving it.
    private void ShowList()
    {
        _editorOpen = false;
        _open = null;
        ListScroll.Visibility = Visibility.Visible;
        EditorScroll.Visibility = Visibility.Collapsed;
        CompositionList.SelectedItem = null;
    }

    private void ShowEditor()
    {
        _editorOpen = true;
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
    }

    // Opens the editor on a new composition: no choice, the default name, and an empty stage.
    private void OpenNew()
    {
        _open = null;
        _status = string.Empty;
        ShowEditor();
        Quietly(() =>
        {
            LayoutBox.SelectedItem = null;
            ImageBox.SelectedItem = null;
            ShowNewForm();
        });
        ApplyState();
    }
}

// A row of the list: the composition, and why its menu cannot open (null when it can). ToString is the name, which is what
// assistive technology reads for the row.
internal sealed record CompositionRow(CompositionParams Composition, string? Blocked)
{
    public string Name => Composition.Name;

    public bool CanEdit => Blocked == null;

    public string ActionsName => "Edit or remove " + Name;

    public string ActionsHelp => Blocked ?? "Edits or removes this composition.";

    // The "..." button of the row: the identifier of the composition is in its id.
    public string ActionsId =>
        "composition.composition" + Composition.Id.GetValueOrDefault().ToString(CultureInfo.InvariantCulture) + "-actions-button";

    public override string ToString() => Name;
}
