// The Source tab of the Nails page (spec 012, User Story 1, FR-003 to FR-006): the Support, Zone and Image dropdowns, each entry
// with its thumbnail and its accessible name. Choosing a support resets the zone to New zone.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    // The Tag of the entries that are not a project item: New zone and No picture.
    private const string NewZoneKey = "new";
    private const string NoPictureKey = "none";
    private const string NoPictureName = "No picture";
    private const string NewZoneLabel = "New zone";

    // The dropdown entries of a box, with their thumbnail and their accessible name. A disabled entry gives its reason as help text.
    internal static ComboBoxItem EntryOf(object key, string name, UIElement content, string? automationId = null,
                                         string? disabledReason = null)
    {
        var item = new ComboBoxItem { Tag = key, Content = content, IsEnabled = disabledReason == null };
        AutomationProperties.SetName(item, name);
        AutomationProperties.SetHelpText(item, disabledReason ?? string.Empty);
        if (automationId != null)
            AutomationProperties.SetAutomationId(item, automationId);
        return item;
    }

    // Selects the entry of a box whose Tag is the key. Nothing is selected when no entry has it.
    private static void SelectEntry(ComboBox box, object? key) =>
        box.SelectedItem = box.Items.OfType<ComboBoxItem>().FirstOrDefault(item => Equals(item.Tag, key));

    // A thumbnail-and-text row of a dropdown. The thumbnail has a column of ThumbnailSize, so the text starts at the same x in every
    // entry, with or without a second line.
    private static Grid RowOf(UIElement thumbnail, string text, string? subline = null)
    {
        var labels = new StackPanel { Spacing = 0, VerticalAlignment = VerticalAlignment.Center };
        labels.Children.Add(new TextBlock { Text = text, TextTrimming = TextTrimming.CharacterEllipsis });
        if (!string.IsNullOrEmpty(subline))
            labels.Children.Add(new TextBlock { Text = subline, Opacity = 0.7 });
        var row = new Grid { ColumnSpacing = 12 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(ThumbnailSize) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.Children.Add(thumbnail);
        Grid.SetColumn(labels, 1);
        row.Children.Add(labels);
        return row;
    }

    // The Support dropdown: the 2D supports of the project, each with its name and the number of zones stored on it.
    private void ShowSupports()
    {
        Quietly(() =>
        {
            SupportBox.Items.Clear();
            foreach (FrameInfo support in _supports)
            {
                int zones = _zones.Count(zone => zone.FrameId == (int)support.Id);
                UIElement thumbnail = SupportThumbnail(support);
                SupportBox.Items.Add(EntryOf(support.Id, support.Name,
                    RowOf(thumbnail, support.Name, Plural(zones, "zone") + " stored")));
            }
            SelectEntry(SupportBox, _frameId);
            SupportBox.IsEnabled = _supports.Count > 0;
        });
        ShowZones();
    }

    private void SupportBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_loading && SupportBox.SelectedItem is ComboBoxItem { Tag: uint frameId })
            ChooseSupport(frameId);
    }

    // The support chosen: its zone is New zone, with the default sizes and an unused name.
    private void ChooseSupport(uint frameId)
    {
        _frameId = frameId;
        _zoneId = null;
        _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
        ResetZoneDefaults();
        ShowZones();
        ShowZoneBoxes();
        Changed();
    }

    // The Zone dropdown: New zone first, then the stored zones of the chosen support, each with its shape and its use count.
    private void ShowZones()
    {
        var entries = new List<ComboBoxItem>();
        bool supportChosen = ChosenFrame != null;
        entries.Add(EntryOf(NewZoneKey, NewZoneLabel, RowOf(NewZoneThumbnail(), NewZoneLabel), null,
            supportChosen ? null : "Choose a support first."));
        foreach (ZoneSummary zone in ZonesOfSupport(_frameId))
        {
            string name = $"{zone.Name}, used by {Plural(zone.UseCount, "composition")}";
            UIElement thumbnail = ZoneThumbnail(zone.Id);
            entries.Add(EntryOf(zone.Id, name, RowOf(thumbnail, zone.Name, Plural(zone.UseCount, "composition"))));
        }
        Quietly(() =>
        {
            ZoneBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                ZoneBox.Items.Add(entry);
            SelectEntry(ZoneBox, _zoneId is int zoneId ? (object)zoneId : NewZoneKey);
            ZoneBox.IsEnabled = supportChosen;
        });
    }

    // The zones of a support, in the order of the list.
    private IEnumerable<ZoneSummary> ZonesOfSupport(uint? frameId) => _zones.Where(zone => zone.FrameId == (int?)frameId);

    private void ZoneBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ZoneBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is int zoneId)
            _zoneId = zoneId;
        else if (Equals(key, NewZoneKey) && _zoneId != null)
        {
            _zoneId = null;
            _zoneName = UniqueName(NewZoneName, _zones.Select(zone => zone.Name));
            ResetZoneDefaults();
        }
        else
            return;
        ShowZoneBoxes();
        Changed();
    }

    // The Image dropdown: No picture first, then each picture of the project with its thumbnail, its name and its type.
    private void ShowImages()
    {
        var entries = new List<ComboBoxItem>
        {
            EntryOf(NoPictureKey, NoPictureName, RowOf(PlaceholderThumbnail(), NoPictureName), "nails.image-none"),
        };
        foreach (ImageItem image in _images)
        {
            string type = TypeLabel(KindOf(image));
            string name = type.Length == 0 ? image.Name : $"{image.Name}, {type}";
            entries.Add(EntryOf(image.Id, name, RowOf(ImageThumbnail(image), image.Name, type),
                "nails.image-" + image.Id.ToString(CultureInfo.InvariantCulture)));
        }
        Quietly(() =>
        {
            ImageBox.Items.Clear();
            foreach (ComboBoxItem entry in entries)
                ImageBox.Items.Add(entry);
            SelectEntry(ImageBox, _imageId is uint imageKey ? (object)imageKey : NoPictureKey);
        });
        ShowPictureType();
    }

    private void ImageBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading || ImageBox.SelectedItem is not ComboBoxItem { Tag: var key })
            return;
        if (key is uint imageId)
            ChooseImage(imageId);
        else if (Equals(key, NoPictureKey))
            ChooseImage(null);
    }

    // The image chosen: its picture kind is the type it has on the Images page. A fill the kind does not allow goes back to
    // outline, and the page says so.
    private void ChooseImage(uint? imageId)
    {
        string previous = _fill;
        _imageId = imageId;
        string? reason = FillRefusal(_fill);
        if (reason != null)
            _fill = FillOutline;
        ShowPictureType();
        ShowFills();
        ShowParameters();
        ShowPicture();
        ShowShapeItems();
        Changed();
        if (reason != null)
            ShowRefusal($"Fill set to Outline. {FillLabel(previous)} {NoticeReason()}.");
    }

    // The reason after the fill name in the notice. Without a picture the native reason reads "a fill needs a picture",
    // which is not a sentence after the name, so the notice states the need itself (FR-019).
    private string NoticeReason() => PictureKindNow == PictureKind.None ? "needs a picture" : "needs solid shapes";

    // The picture type of the chosen image, read only, under the Image dropdown.
    private void ShowPictureType() => PictureTypeText.Text = PictureTypeLabel();
}
