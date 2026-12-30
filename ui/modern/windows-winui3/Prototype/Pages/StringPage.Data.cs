// The Data sub-tab of the String editor (contracts/ui.md section 4): the name, the support, the fixed nail set, the image, the
// anchored nail set of the image, the placement and the spools. The String takes one nail source, chosen with StringNailRules:
// exactly one side is a set, and the other side reads No nails.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    // The Tag of the No nails item of a nail dropdown. A set item is tagged with its set id.
    private const string NoNailsTag = "no-nails";
    // The text of the No nails item of a nail dropdown.
    private const string NoNailsText = "No nails";

    // The spools the String takes, in weaving order: the first is woven first (Spools is at least one for a computation).
    private IReadOnlyList<uint> _spools = Array.Empty<uint>();

    // The nail choice of the String, as the dropdowns show it.
    private NailChoice CurrentNailChoice() => new NailChoice(_fixedSetId, _anchoredSetId);

    // The sets the chosen support and image offer, and whether the image is a solid shape image.
    private NailFacts CurrentNailFacts() => new NailFacts(FixedSetsOfSupport().Select(set => (uint)set.Id).ToList(),
        AnchoredSetsOfImage(_imageId).Select(set => set.Id).ToList(), SolidImage);

    // The reason the nail source is not valid, null when it is valid.
    private string? NailProblem() => StringNailRules.RefusalOf(CurrentNailFacts(), CurrentNailChoice());

    // The reason the nail source blocks a save, null when it does not. A solid shape image always takes the rule. Any other String
    // is incomplete until its support and its image are chosen: Start names the missing item first, and the save keeps it.
    private string? SaveNailProblem() => (_supportId != null && _imageId != null) || SolidImage ? NailProblem() : null;

    // Shows the reason the nail source cannot be saved under the nail dropdowns, collapsed when there is none.
    private void ShowNailProblem()
    {
        string? problem = SaveNailProblem();
        NailProblemText.Text = problem ?? string.Empty;
        NailProblemText.Visibility = VisibleIf(problem != null);
    }

    // Saves the String through the nail rule. A refused nail source is shown with its reason, and nothing is saved.
    private async Task<bool> SaveWithNailRuleAsync()
    {
        string? problem = SaveNailProblem();
        if (problem != null)
        {
            ShowRefusal(SaveFailed(problem));
            return false;
        }
        return await SaveAsync();
    }

    // Fills the support dropdown with the supports of the project, the chosen one selected.
    private void ShowSupportBox()
    {
        Quietly(() =>
        {
            SupportBox.Items.Clear();
            foreach (SupportItem support in _supports)
            {
                var item = new ComboBoxItem { Content = support.Name, Tag = support.Id };
                SupportBox.Items.Add(item);
                if (support.Id == _supportId)
                    SupportBox.SelectedItem = item;
            }
            if (_supportId == null)
                SupportBox.SelectedItem = null;
        });
    }

    // The image as the dropdown names it: its name, then its type (FR-006), as "Portrait, Photograph".
    private static string ImageChoiceText(ImageItem image) =>
        image.TypeName.Length == 0 ? image.Name : image.Name + ", " + image.TypeName;

    // Fills the image dropdown with the images of the project, the chosen one selected.
    private void ShowImageBox()
    {
        Quietly(() =>
        {
            ImageBox.Items.Clear();
            foreach (ImageItem image in _images)
            {
                var item = new ComboBoxItem { Content = ImageChoiceText(image), Tag = image.Id };
                ImageBox.Items.Add(item);
                if (image.Id == _imageId)
                    ImageBox.SelectedItem = item;
            }
            if (_imageId == null)
                ImageBox.SelectedItem = null;
        });
    }

    // Fills the fixed nail set dropdown: No nails, then the sets of the support, the chosen one selected. Its placeholder shows the
    // reason of FixedSetReason. Its enabled state comes from FixedSetDisabledReason, applied by ApplyEditableState.
    private void ShowFixedSetBox()
    {
        NailFacts facts = CurrentNailFacts();
        IReadOnlyList<FixedSetSummary> sets = FixedSetsOfSupport();
        int selected = StringNailRules.FixedShowsNoNails(facts, CurrentNailChoice()) ? 0 : -1;
        Quietly(() =>
        {
            FixedSetBox.Items.Clear();
            FixedSetBox.Items.Add(new ComboBoxItem
            {
                Content = NoNailsText, Tag = NoNailsTag, IsEnabled = StringNailRules.FixedNoNailsEnabled(facts),
            });
            for (int i = 0; i < sets.Count; i++)
            {
                FixedSetSummary set = sets[i];
                FixedSetBox.Items.Add(new ComboBoxItem { Content = set.Name, Tag = set.Id });
                if (_fixedSetId == (uint)set.Id)
                    selected = i + 1;
            }
            FixedSetBox.SelectedIndex = selected;
        });
        FixedSetBox.PlaceholderText = FixedSetReason() ?? StringNailRules.FixedNeededReason;
        ApplyEditableState();
    }

    private IReadOnlyList<FixedSetSummary> FixedSetsOfSupport() =>
        _supportId is uint support ? Fixed.FixedSetsOf((int)support) : Array.Empty<FixedSetSummary>();

    // The reason the fixed nail set dropdown has no set to list: the support has none, or the image is solid. Null when it lists
    // sets to choose from.
    private string? FixedSetReason()
    {
        NailFacts facts = CurrentNailFacts();
        if (facts.Solid)
            return StringNailRules.SolidFixedReason;
        return StringNailRules.FixedBoxEnabled(facts) ? null : StringNailRules.NoFixedSetReason;
    }

    // The reason the fixed nail set dropdown is disabled. It is the reason of FixedSetReason.
    private string? FixedSetDisabledReason() => FixedSetReason();

    // A support change chooses the nail source the new support gives (StringNailRules.AfterSupportChange).
    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || SupportBox.SelectedItem is not ComboBoxItem { Tag: uint id })
            return;
        _supportId = id;
        SetNailChoice(StringNailRules.AfterSupportChange(CurrentNailFacts(), CurrentNailChoice()));
        ShowFixedSetBox();
        ShowAnchoredSetBox();
        ShowParameterControls();
        RangeChanged();
    }

    // An image change chooses the nail source the new image gives (StringNailRules.AfterImageChange).
    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox.SelectedItem is not ComboBoxItem { Tag: uint id })
            return;
        _imageId = id;
        _geometry = JobsEntry.ImageGeometryOf(Session, id);
        _adjustments = JobsEntry.ImageAdjustmentsOf(Session, id);
        _canvas = null;
        SetNailChoice(StringNailRules.AfterImageChange(CurrentNailFacts(), CurrentNailChoice()));
        ShowFixedSetBox();
        ShowAnchoredSetBox();
        ShowParameterControls();
        RangeChanged();
    }

    private void FixedSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || FixedSetBox.SelectedItem is not ComboBoxItem item)
            return;
        NailChoice next = item.Tag is int set
            ? StringNailRules.AfterFixedSet((uint)set)
            : StringNailRules.AfterFixedNoNails(CurrentNailFacts());
        SetNailChoice(next);
        // The fixed dropdown raised this event and keeps its items: rebuilding it inside its own SelectionChanged crashes XAML.
        // Its items depend on the support and the image only, and its selection is the one just chosen.
        ShowAnchoredSetBox();
        ShowParameterControls();
        RangeChanged();
    }

    // Fills the anchored nail set dropdown: No nails, then the sets of the chosen image, the chosen one selected. The dropdown is
    // always shown. Its placeholder shows the reason of AnchoredSetReason, and its enabled state comes from ApplyEditableState.
    // The No nails entry is disabled with its reason (AnchoredNoNailsReason) as tooltip and help text.
    private void ShowAnchoredSetBox()
    {
        NailFacts facts = CurrentNailFacts();
        IReadOnlyList<AnchoredSet> sets = AnchoredSetsOfImage(_imageId);
        int selected = StringNailRules.AnchoredShowsNoNails(facts, CurrentNailChoice()) ? 0 : -1;
        string? noNailsReason = StringNailRules.AnchoredNoNailsReason(facts);
        Quietly(() =>
        {
            AnchoredSetBox.Items.Clear();
            var noNails = new ComboBoxItem { Content = NoNailsText, Tag = NoNailsTag, IsEnabled = noNailsReason == null };
            ToolTipService.SetToolTip(noNails, noNailsReason);
            AutomationProperties.SetHelpText(noNails, noNailsReason ?? string.Empty);
            AnchoredSetBox.Items.Add(noNails);
            for (int i = 0; i < sets.Count; i++)
            {
                AnchoredSet set = sets[i];
                AnchoredSetBox.Items.Add(new ComboBoxItem { Content = set.Name, Tag = set.Id });
                if (_anchoredSetId == set.Id)
                    selected = i + 1;
            }
            AnchoredSetBox.SelectedIndex = selected;
        });
        AnchoredSetBox.PlaceholderText = AnchoredSetReason() ?? StringNailRules.AnchoredNeededReason;
        ApplyEditableState();
    }

    // The anchored sets of an image, in the order of the project. None without an image.
    private IReadOnlyList<AnchoredSet> AnchoredSetsOfImage(uint? image) =>
        image is uint id ? SetsOfImage(JobsEntry.AnchoredSetsOf(Session), id) : Array.Empty<AnchoredSet>();

    // The reason the anchored nail set dropdown has no set to list: the image has none. Null when a set can be chosen.
    private string? AnchoredSetReason() =>
        StringNailRules.AnchoredBoxEnabled(CurrentNailFacts()) ? null : StringNailRules.NoAnchoredSetReason;

    // Stores the nail source a choice gives: a fixed nail set or an anchored set, never both.
    private void SetNailChoice(NailChoice choice)
    {
        _fixedSetId = choice.Layout;
        _anchoredSetId = choice.Anchored;
    }

    private void AnchoredSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || AnchoredSetBox.SelectedItem is not ComboBoxItem item)
            return;
        NailChoice next = item.Tag is uint set
            ? StringNailRules.AfterAnchoredSet(set)
            : StringNailRules.AfterAnchoredNoNails(CurrentNailFacts());
        SetNailChoice(next);
        // The anchored dropdown raised this event and keeps its items (see FixedSetBox_SelectionChanged).
        ShowFixedSetBox();
        ShowParameterControls();
        RangeChanged();
    }

    private void NameBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (!_loading)
            ApplyState();
    }

    // A change of the nail source, the image or the support: the stage and the Start state follow it. Nothing is saved (the
    // String is saved when a sub-tab or the editor changes, contracts/ui.md section 4).
    private void RangeChanged()
    {
        if (_stringId == null)
            ShowCoreDefaults();
        _ = ShowStageAsync();
        ApplyState();
    }

    // Shows the spools of the project, the String's chosen ones selected in the order of the String.
    private void ShowSpools()
    {
        IReadOnlyList<SpoolItem> spools = Session.HasProject
            ? SpoolItems.Read(Session).Select(record => new SpoolItem(record)).ToList()
            : Array.Empty<SpoolItem>();
        Quietly(() =>
        {
            SpoolPicker.ItemsSource = spools;
            SpoolPicker.SelectedItems.Clear();
            foreach (uint id in _spools)
                if (spools.FirstOrDefault(spool => spool.Id == id) is SpoolItem chosen)
                    SpoolPicker.SelectedItems.Add(chosen);
        });
        ShowSpoolOrder();
        UpdateOpacity();
    }

    // A change of the picker keeps the order of the spools still chosen. The spools added go to the end.
    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        IReadOnlyList<uint> chosen = SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(spool => spool.Id).ToList();
        IReadOnlyList<uint> added = e.AddedItems.OfType<SpoolItem>().Select(spool => spool.Id).ToList();
        _spools = SpoolOrder.AfterSelection(_spools, chosen, added);
        SpoolsChanged();
    }

    // The spools of the String changed: the order list, the opacity, the core defaults of a new String and the Start state follow.
    private void SpoolsChanged()
    {
        ShowSpoolOrder();
        UpdateOpacity();
        if (_stringId == null)
            ShowCoreDefaults();
        ApplyState();
    }

    // Shows the chosen spools in weaving order, each with its place (1 is woven first). The list is shown when a spool is chosen.
    private void ShowSpoolOrder()
    {
        IEnumerable<SpoolItem> all = PickerSpools();
        var rows = new List<WeavingRow>();
        for (int index = 0; index < _spools.Count; index++)
            if (all.FirstOrDefault(spool => spool.Id == _spools[index]) is SpoolItem spool)
                rows.Add(new WeavingRow(spool, index + 1));
        uint? selected = SelectedOrderRow()?.Id;
        Quietly(() =>
        {
            SpoolOrderPanel.Visibility = Show(rows.Count > 0);
            SpoolOrderList.ItemsSource = rows;
            SpoolOrderList.SelectedIndex = rows.FindIndex(row => row.Id == selected);
        });
        ShowMoveButtons();
    }

    private WeavingRow? SelectedOrderRow() => SpoolOrderList.SelectedItem as WeavingRow;

    // The spools the picker lists, in the order of the project.
    private IEnumerable<SpoolItem> PickerSpools() => SpoolPicker.ItemsSource as IEnumerable<SpoolItem> ?? Array.Empty<SpoolItem>();

    // The move buttons act on the row selected in the order list. Each is enabled when that spool has a neighbour in its direction,
    // and only while the editing controls are enabled.
    private void ShowMoveButtons()
    {
        uint? selected = SelectedOrderRow()?.Id;
        bool editable = OrderEditable();
        SpoolUpButton.IsEnabled = SpoolOrder.CanMoveNow(editable, _spools, selected, SpoolStep.Up);
        SpoolDownButton.IsEnabled = SpoolOrder.CanMoveNow(editable, _spools, selected, SpoolStep.Down);
    }

    // Whether the order can change now: a project is open, and the editing controls are enabled (not read-only, no run).
    private bool OrderEditable() => Session.HasProject && EditingReason() == null;

    private void SpoolOrderList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading)
            ShowMoveButtons();
    }

    private void SpoolUp_Click(object sender, RoutedEventArgs e) => MoveSpool(SpoolStep.Up);

    private void SpoolDown_Click(object sender, RoutedEventArgs e) => MoveSpool(SpoolStep.Down);

    // Moves the spool selected in the order list one place in the step. Nothing moves while the move is not allowed (CanMoveNow).
    private void MoveSpool(SpoolStep step)
    {
        uint? selected = SelectedOrderRow()?.Id;
        if (!SpoolOrder.CanMoveNow(OrderEditable(), _spools, selected, step) || selected is not uint id)
            return;
        _spools = SpoolOrder.Moved(_spools, id, step);
        SpoolsChanged();
    }

    // The image position and size, from the stage. Without an image they show their defaults.
    private void ShowPlacement()
    {
        bool hasImage = _imageId != null;
        (double x, double y) = hasImage ? Stage.ImageOffsetMm : (0.0, 0.0);
        Quietly(() =>
        {
            ImageXBox.Value = Math.Round(x, 3);
            ImageYBox.Value = Math.Round(y, 3);
            SizeSlider.Value = _placement.ZoomPercent;
            ImageXBox.IsEnabled = hasImage;
            ImageYBox.IsEnabled = hasImage;
            SizeSlider.IsEnabled = hasImage;
            ResetPlacementButton.IsEnabled = hasImage;
        });
    }

    // The position is in millimetres from the centre of the support. The stage turns it into the stored pan and crop.
    private void Image_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading || double.IsNaN(ImageXBox.Value) || double.IsNaN(ImageYBox.Value))
            return;
        Stage.ImageOffsetMm = (ImageXBox.Value, ImageYBox.Value);
        PlacementChanged();
    }

    // The size is a percentage of the image, from 10 to 300. The stage holds the zoom, so the stage changes with the slider.
    private void Size_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_loading)
            return;
        if (Stage.Geometry is StringGeometry geometry)
            Quietly(() => Stage.Geometry = geometry with { ZoomPercent = e.NewValue });
        PlacementChanged();
    }

    // Reset position and size: 0 mm, 0 mm and 100 %.
    private void ResetPlacement_Click(object sender, RoutedEventArgs e)
    {
        if (_imageId == null)
            return;
        Stage.ImageOffsetMm = (0, 0);
        if (Stage.Geometry is StringGeometry geometry)
            Stage.Geometry = geometry with { ZoomPercent = 100 };
        ShowPlacement();
        PlacementChanged();
    }

    // Keeps the placement of the editor in step with the stage (the zoom, the pan and the crop).
    private void PlacementChanged()
    {
        if (_loading)
            return;
        if (Stage.Geometry is StringGeometry geometry && _canvas is (int Width, int Height) canvas)
            _placement = StringStage.PlacementOf(geometry, canvas, Stage.ImageBoxSize);
        RefreshAnchoredNails();
        ApplyState();
    }

    // The support and the image of the String, or 0 when none is chosen: the core keeps such a String as incomplete.
    private uint SupportOrZero => _supportId ?? 0;

    private uint ImageOrZero => _imageId ?? 0;

    // ---- the opacity of the spool the job takes ----

    // The first spool of the String's order is the spool of the job (JobSpool). Its opacity is shown in the field, which is
    // shown only while a spool is chosen. Showing a value saves nothing.
    private void UpdateOpacity()
    {
        SpoolRecord? spool = ChosenSpool();
        bool loading = _loading;
        _loading = true;
        try
        {
            OpacityFrame.Visibility = Show(spool != null);
            OpacityBox.Value = spool?.Opacity ?? double.NaN;
            OpacityProblem(); // the stored value takes off the frame of a refused value
        }
        finally
        {
            _loading = loading;
        }
    }

    // A valid value is saved in the spool at once. A value out of range is framed (OpacityProblem) and not saved. It is not kept
    // when the String is left (UpdateOpacity shows the stored value again).
    private void Opacity_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading || OpacityProblem() != null)
            return;
        _ = SaveOpacityAsync();
    }

    // Saves the opacity in the first spool of the order, as the Spools page saves a spool: the spool is read again from the project,
    // so that its other members are kept, and the dependents of the change are asked first. A value the spool holds is not written.
    private async Task SaveOpacityAsync()
    {
        SpoolRecord? spool = ChosenSpool();
        if (spool == null)
            return;
        double opacity = Math.Round(OpacityBox.Value, 4);
        if (opacity == spool.Opacity)
            return;
        uint id = spool.Id;
        string json = SpoolItems.ChangedJson(spool, spool.Name, null, opacity, null, null);
        SessionResult result = await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindSpool, id, json, confirm),
            Native.KindSpool, id, DependentsChange.Change, "Changing the spool \"" + spool.Name + "\"");
        if (result.Succeeded)
        {
            _ = RefreshPreviewAsync();
            return;
        }
        UpdateOpacity(); // the field shows the stored opacity again: a refused or cancelled change is not kept
        if (!result.Cancelled)
            Notice.Error("Save the opacity", result.Reason, result.Unchanged.Length > 0 ? result.Unchanged : Unchanged,
                         "Change the opacity, then try again.");
    }

    // The first spool of the String's order, read from the project as it stands; null when the String has none.
    private SpoolRecord? ChosenSpool()
    {
        if (_spools.Count == 0)
            return null;
        uint id = _spools[0];
        return SpoolItems.Read(Session).FirstOrDefault(record => record.Id == id);
    }
}

// One row of the weaving order list: a chosen spool and its place, 1 for the spool woven first.
internal sealed record WeavingRow(SpoolItem Spool, int Place)
{
    public uint Id => Spool.Id;

    public string PlaceText => Place.ToString(CultureInfo.InvariantCulture);

    public string Name => Spool.Name;

    public Brush Fill => Spool.Fill;
}

// The weaving order of the spools of a String: the order of its spools array, where the first spool is woven first.
internal static class SpoolOrder
{
    // The order after a change of the picker: the spools still chosen keep their order, and each added spool goes to the end.
    internal static IReadOnlyList<uint> AfterSelection(IReadOnlyList<uint> order, IReadOnlyList<uint> chosen, IReadOnlyList<uint> added)
    {
        List<uint> result = order.Where(id => chosen.Contains(id)).ToList();
        foreach (uint id in added)
            if (chosen.Contains(id) && !result.Contains(id))
                result.Add(id);
        return result;
    }

    // Whether the spool can move one place in the step: a spool in the order that is not the first (up) or the last (down).
    internal static bool CanMove(IReadOnlyList<uint> order, uint id, SpoolStep step)
    {
        int index = order.ToList().IndexOf(id);
        return index >= 0 && (step == SpoolStep.Up ? index > 0 : index < order.Count - 1);
    }

    // Whether a move is allowed now: the editing controls are enabled, and the selected spool can move in the step.
    internal static bool CanMoveNow(bool editable, IReadOnlyList<uint> order, uint? selected, SpoolStep step) =>
        editable && selected is uint id && CanMove(order, id, step);

    // The order with the spool swapped with its neighbour in the step. The order does not change when the spool cannot move.
    internal static IReadOnlyList<uint> Moved(IReadOnlyList<uint> order, uint id, SpoolStep step)
    {
        if (!CanMove(order, id, step))
            return order;
        List<uint> result = order.ToList();
        int from = result.IndexOf(id);
        int to = step == SpoolStep.Up ? from - 1 : from + 1;
        (result[from], result[to]) = (result[to], result[from]);
        return result;
    }

    // The items in the order of the ids: each id gives its first item, and an id that no item has is left out.
    internal static IReadOnlyList<T> InOrder<T>(IReadOnlyList<uint> order, IEnumerable<T> items, Func<T, uint> idOf)
    {
        List<T> list = items.ToList();
        return order.SelectMany(id => list.Where(item => idOf(item) == id).Take(1)).ToList();
    }
}

// The direction of a move in the weaving order: Up is earlier (woven sooner), Down is later.
internal enum SpoolStep
{
    Up,
    Down,
}
