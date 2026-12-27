// The Data sub-tab of the String editor (contracts/ui.md section 4): the name, the support, the fixed nail set, the anchored nail
// set of the image, the image, the image position and size, and the spools. The String takes one nail source: a fixed nail set
// of its support, or an anchored set of its image. The exclusive rule (spec FR-020) comes from JobsEntry.NailSourcesOf: a support
// with fixed nail sets and an image with anchored sets are never chosen together, and the disabled item gives its reason.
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

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class StringPage
{
    private const string SupportFixedReason = "This support has fixed nails. The image has anchored nails.";
    internal const string ImageAnchoredReason = "This image has anchored nails. The support has fixed nails.";
    internal const string NoFixedSetReason = "This support has no fixed nail set.";
    // The placeholder of the fixed nail set dropdown when no reason applies.
    private const string FixedSetPlaceholder = "No fixed nail set";

    // The spools the String takes, in the order the core stores them (Spools is at least one for a computation).
    private IReadOnlyList<uint> _spools = Array.Empty<uint>();

    // True when the support has fixed nail sets (the core's rule, NailSourcesOf).
    private bool SupportHasFixed(uint? support) =>
        support is uint id && _sources.Frames.TryGetValue(id, out FrameSource? source) && source.Fixed;

    // True when the image has anchored rules (the core's rule, NailSourcesOf).
    private bool ImageIsAnchored(uint? image) =>
        image is uint id && _sources.Images.TryGetValue(id, out ImageSource? source) && source.Anchored;

    // Fills the support dropdown. A support with fixed nails is disabled while the chosen image has anchored rules.
    private void ShowSupportBox()
    {
        Quietly(() =>
        {
            SupportBox.Items.Clear();
            foreach (SupportItem support in _supports)
            {
                bool blocked = ImageIsAnchored(_imageId) && SupportHasFixed(support.Id);
                var item = new ComboBoxItem { Content = support.Name, Tag = support.Id, IsEnabled = !blocked };
                AutomationProperties.SetHelpText(item, blocked ? SupportFixedReason : string.Empty);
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

    // Fills the image dropdown. An image with anchored rules is disabled while the chosen support has fixed nail sets.
    private void ShowImageBox()
    {
        Quietly(() =>
        {
            ImageBox.Items.Clear();
            foreach (ImageItem image in _images)
            {
                bool blocked = SupportHasFixed(_supportId) && ImageIsAnchored(image.Id);
                var item = new ComboBoxItem { Content = ImageChoiceText(image), Tag = image.Id, IsEnabled = !blocked };
                AutomationProperties.SetHelpText(item, blocked ? ImageAnchoredReason : string.Empty);
                ImageBox.Items.Add(item);
                if (image.Id == _imageId)
                    ImageBox.SelectedItem = item;
            }
            if (_imageId == null)
                ImageBox.SelectedItem = null;
        });
    }

    // Fills the fixed nail set dropdown with the sets of the support, the chosen one selected. Its placeholder shows the reason
    // of FixedSetReason. Its enabled state comes from FixedSetDisabledReason, applied with the other controls.
    private void ShowFixedSetBox()
    {
        IReadOnlyList<FixedSetSummary> sets = FixedSetsOfSupport();
        Quietly(() =>
        {
            FixedSetBox.Items.Clear();
            foreach (FixedSetSummary set in sets)
            {
                var item = new ComboBoxItem { Content = set.Name, Tag = set.Id };
                FixedSetBox.Items.Add(item);
                if (set.Id == _fixedSetId)
                    FixedSetBox.SelectedItem = item;
            }
        });
        FixedSetBox.PlaceholderText = FixedSetReason() ?? FixedSetPlaceholder;
        ApplyEditableState();
    }

    private IReadOnlyList<FixedSetSummary> FixedSetsOfSupport() =>
        _supportId is uint support ? Fixed.FixedSetsOf((int)support) : Array.Empty<FixedSetSummary>();

    // The reason of the fixed nail set dropdown (contracts/ui.md section 4, FR-020): the support has no fixed nail set, or the
    // image has anchored rules. Null when the dropdown lists sets to choose from.
    private string? FixedSetReason() => FixedSetReasonOf(FixedSetsOfSupport().Count > 0, ImageIsAnchored(_imageId));

    // The reason the fixed nail set dropdown is disabled. Only the anchored rules of the image disable it, because the core
    // refuses a String with both nail sources. Null when the dropdown can be chosen, with or without a set.
    private string? FixedSetDisabledReason() => FixedSetBoxEnabled(ImageIsAnchored(_imageId)) ? null : FixedSetReason();

    // The fixed nail set dropdown is enabled unless the image has anchored nails.
    internal static bool FixedSetBoxEnabled(bool imageAnchored) => !imageAnchored;

    // The reason of the fixed nail set dropdown: the support has no set, else the image has anchored nails. With no set, the
    // reason is the missing set, even when the image has anchored nails. Null when the support has sets and the image has no
    // anchored nails.
    internal static string? FixedSetReasonOf(bool supportHasSets, bool imageAnchored) =>
        !supportHasSets ? NoFixedSetReason : imageAnchored ? ImageAnchoredReason : null;

    // A support change clears the fixed nail set, and the new support selects its set when it has exactly one.
    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || SupportBox.SelectedItem is not ComboBoxItem { Tag: uint id })
            return;
        _supportId = id;
        _fixedSetId = FixedSetOf(id);
        // A support with fixed nail sets takes no anchored set (the core refuses both).
        if (FixedSetsOfSupport().Count > 0)
            _anchoredSetId = null;
        ShowFixedSetBox();
        ShowImageBox();
        RangeChanged();
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox.SelectedItem is not ComboBoxItem { Tag: uint id })
            return;
        _imageId = id;
        _anchoredSetId = AnchoredSetOfImage(id);
        _geometry = JobsEntry.ImageGeometryOf(Session, id);
        _adjustments = JobsEntry.ImageAdjustmentsOf(Session, id);
        _canvas = null;
        ShowSupportBox();
        ShowFixedSetBox();
        ShowAnchoredSetBox();
        ShowParameterControls();
        RangeChanged();
    }

    private void FixedSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || FixedSetBox.SelectedItem is not ComboBoxItem { Tag: int set })
            return;
        SetNailChoice(AfterLayoutChoice((uint)set));
        RangeChanged();
    }

    // Fills the anchored nail set dropdown with the sets of the chosen image, the chosen one selected. The dropdown is shown only
    // when the image has sets. Its enabled state and reason come from AnchoredSetReason, applied with the other controls.
    private void ShowAnchoredSetBox()
    {
        IReadOnlyList<AnchoredSet> sets = AnchoredSetsOfImage(_imageId);
        Quietly(() =>
        {
            AnchoredSetBox.Items.Clear();
            foreach (AnchoredSet set in sets)
            {
                var item = new ComboBoxItem { Content = set.Name, Tag = set.Id };
                AnchoredSetBox.Items.Add(item);
                if (set.Id == _anchoredSetId)
                    AnchoredSetBox.SelectedItem = item;
            }
        });
        AnchoredSetTitle.Visibility = VisibleIf(sets.Count > 0);
        AnchoredSetBox.Visibility = VisibleIf(sets.Count > 0);
        ApplyEditableState();
    }

    // The anchored sets of an image, in the order of the project. None without an image.
    private IReadOnlyList<AnchoredSet> AnchoredSetsOfImage(uint? image) =>
        image is uint id ? SetsOfImage(JobsEntry.AnchoredSetsOf(Session), id) : Array.Empty<AnchoredSet>();

    // The anchored set an image selects on its own (AnchoredSetAfterImageChange), or none.
    private uint? AnchoredSetOfImage(uint? image) => AnchoredSetAfterImageChange(AnchoredSetsOfImage(image));

    // The reason the anchored nail set dropdown is disabled: the support has fixed nail sets, which the core refuses with an
    // anchored set. Null when a set can be chosen.
    private string? AnchoredSetReason() => FixedSetsOfSupport().Count > 0 ? SupportFixedReason : null;

    // Stores the nail source a choice gives: a fixed nail set or an anchored set, never both.
    private void SetNailChoice(NailChoice choice)
    {
        _fixedSetId = choice.Layout;
        _anchoredSetId = choice.Anchored;
    }

    private void AnchoredSetBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || AnchoredSetBox.SelectedItem is not ComboBoxItem { Tag: uint set })
            return;
        SetNailChoice(AfterAnchoredChoice(set));
        RangeChanged();
    }

    // The fixed nail set a support selects: the only one it has (FixedSetAfterSupportChange), none otherwise.
    private uint? FixedSetOf(uint? support)
    {
        if (support is not uint id)
            return null;
        int? only = FixedSetAfterSupportChange(Fixed.FixedSetsOf((int)id).Select(set => set.Id).ToList());
        return only is int single ? (uint)single : null;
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

    // Shows the spools of the project, the String's chosen ones selected.
    private void ShowSpools()
    {
        IReadOnlyList<SpoolItem> spools = Session.HasProject
            ? SpoolItems.Read(Session).Select(record => new SpoolItem(record)).ToList()
            : Array.Empty<SpoolItem>();
        Quietly(() =>
        {
            SpoolPicker.ItemsSource = spools;
            SpoolPicker.SelectedItems.Clear();
            foreach (SpoolItem spool in spools)
                if (_spools.Contains(spool.Id))
                    SpoolPicker.SelectedItems.Add(spool);
        });
        UpdateOpacity();
    }

    private void SpoolPicker_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        _spools = SpoolPicker.SelectedItems.OfType<SpoolItem>().Select(spool => spool.Id).ToList();
        UpdateOpacity();
        if (_stringId == null)
            ShowCoreDefaults();
        ApplyState();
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
        ApplyState();
    }

    // The support and the image of the String, or 0 when none is chosen: the core keeps such a String as incomplete.
    private uint SupportOrZero => _supportId ?? 0;

    private uint ImageOrZero => _imageId ?? 0;

    // ---- the opacity of the spool the job takes ----

    // The first spool chosen is the spool of the job (PageParameters, JobSpool). Its opacity is shown in the field, which is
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

    // Saves the opacity in the first spool chosen, as the Spools page saves a spool: the spool is read again from the project,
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

    // The first spool chosen, read from the project as it stands; null when none is chosen.
    private SpoolRecord? ChosenSpool()
    {
        SpoolItem? chosen = SpoolPicker.SelectedItems.OfType<SpoolItem>().FirstOrDefault();
        if (chosen == null)
            return null;
        uint id = chosen.Id;
        return SpoolItems.Read(Session).FirstOrDefault(record => record.Id == id);
    }
}
