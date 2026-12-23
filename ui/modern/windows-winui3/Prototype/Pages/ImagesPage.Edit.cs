// The editor of an image of the Images page. A click on a row, or the Edit item of its "…" menu, replaces the list with
// the editor, in the page itself (as the Supports page does). The editor has three sub-tabs: Source (the name, the image
// file, the type, Remove image), Customisation (ImagesPage.Customisation.cs) and Anchored nails (ImagesPage.Anchored.cs).
// "+" opens the editor of the new image on Anchored nails with no fill chosen. The editor is left only once a fill or
// "No anchored nails" is chosen (spec 014 FR-010), so the refusal shows until then.
// OK and leaving the tab store what changed, in this order: the name and the file (through the dependents dialog), the
// anchored rules, the type (through the core, which resets a fill the new type forbids), then the geometry and the
// adjustments. A reset keeps the editor open on Anchored nails with its notice. Back saves a new image as OK does, and changes nothing else. Leaving the tab
// stores the same changes, and the editor then shows the image again.
using System;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class ImagesPage
{
    private const string NothingChanged = "Nothing was changed and the project is unchanged.";

    // The limit of the core for the name of an item (kMaxNameBytes, core/src/format/model/common.hpp), in UTF-8 bytes.
    private const int MaxNameBytes = 256;

    // The sub-tabs of the editor, in their order. The number is the Tag of the SelectorBarItem.
    internal enum Tab
    {
        Source,
        Customisation,
        Anchored,
    }

    // The image chosen with Replace image: the decoded image, its file name, and the mode detected for it.
    private sealed record ChosenImage(DecodedImage Image, string FileName, int Mode);

    // What the person chose in the editor: the name (trimmed, never empty), the type, and the image that replaces
    // the current one (null when the image stays).
    private sealed record EditChoice(string Name, int Type, ChosenImage? Replacement);

    // The image the editor shows: what the project held for it when the editor was opened (the name and size, the type
    // and the mode), and the project it belongs to.
    private sealed record EditedImage(ImageFacts Facts, (int Type, int Mode) Current, string ProjectKey);

    // The image being edited; null while the list is shown.
    private EditedImage? _edited;

    // The image chosen with Replace image (null when the image stays), the reason the last one was refused, and
    // whether the picker is open.
    private ChosenImage? _replacement;
    private string? _replaceProblem;
    private bool _choosing;

    // The sub-tab shown.
    private Tab _tab = Tab.Source;

    // True while the page sets the controls from the editor's state: the events of the controls change nothing.
    private bool _quiet;

    // True once the person changed the editor since it was shown.
    private bool _dirty;

    // The notice of a type change that reset the anchored fill. Null when there is none.
    private string? _resetNotice;

    // The number of images before the "+" that added the image of the editor. Set while the first-run flow waits for
    // the editor to be done. Null otherwise.
    private int? _firstRunCount;

    // True while the editor shows an image added by "+" (ShowEditorOf with newImage). Back saves such an image, as OK does.
    private bool _editingNew;

    // Why a name cannot be kept for an image; null when it can. The name is compared trimmed.
    private static string? NameProblem(string text)
    {
        string name = text.Trim();
        if (name.Length == 0)
            return "The name cannot be empty.";
        if (Encoding.UTF8.GetByteCount(name) > MaxNameBytes)
            return "The name is longer than " + MaxNameBytes + " bytes.";
        return null;
    }

    private static string ProjectKey() => Session.HasProject ? Session.Path + "|" + Session.ProjectId : string.Empty;

    private void InitializeEditor()
    {
        var solidShapesIcon = (DataTemplate)Resources["SolidShapesIconTemplate"];
        var photographIcon = (DataTemplate)Resources["PhotographIconTemplate"];
        EditTypeBox.Items.Add(TypeItem("Solid shapes", solidShapesIcon, TypeSolidShapes));
        EditTypeBox.Items.Add(TypeItem("Photograph", photographIcon, TypePhotograph));
        // The range and the help text of the maximum number of nails (spec FR-015).
        MaxNailsBox.Minimum = MaxNailsMinimum;
        MaxNailsBox.Maximum = MaxNailsMaximum;
        AutomationProperties.SetHelpText(MaxNailsBox, MaxNailsHint);
    }

    // An image type of the list: its icon before its text. The automation name is the text, so a test finds the
    // item by it; the tag is the type.
    private static ComboBoxItem TypeItem(string text, DataTemplate icon, int type)
    {
        var item = new ComboBoxItem
        {
            Tag = type,
            Content = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                Children =
                {
                    (UIElement)icon.LoadContent(),
                    new TextBlock { Text = text },
                },
            },
        };
        AutomationProperties.SetName(item, text);
        return item;
    }

    // Runs `change` with the events of the controls ignored: they set the controls from the editor's state.
    private void Quietly(Action change)
    {
        bool was = _quiet;
        _quiet = true;
        try
        {
            change();
        }
        finally
        {
            _quiet = was;
        }
    }

    // The reason the editor of a new image cannot be left: its anchored choice is still unset. Null when the choice is made.
    // The reason names the way out: a choice, or Remove image on Source.
    internal static string? ChoiceRefusal(bool choiceUnset) => choiceUnset
        ? "Choose a fill of anchored nails, or No anchored nails, first. To drop this image, use Remove image on Source."
        : null;

    // Remove image is enabled unless the page cannot edit. It stays enabled for a new image with no choice: that is its way out.
    internal static bool RemoveImageEnabled(bool busy) => !busy;

    // A new image opens on Anchored nails, an image of the list on Source.
    internal static Tab StartTab(bool newImage) => newImage ? Tab.Anchored : Tab.Source;

    // True while the editor shows an image whose anchored choice is not made yet (a new image, after "+").
    private bool ChoiceUnset => _edited != null && CurrentFill() == null;

    private static Visibility VisibleIf(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;

    // ---- the two views ----

    // Opens the editor on an image of the list. Nothing opens while editing is blocked.
    private void OpenEditor(ImageItem image)
    {
        if (Blocked() != null)
            return;
        _resetNotice = null;
        _firstRunCount = null;
        ShowEditorOf(image.Id, StartTab(newImage: false), newImage: false);
    }

    // Fills the editor with the image `id` as the project holds it now, and shows the `tab`. A new image has no anchored
    // choice yet. False, with the reason shown, when the image or the compute parameters of the project cannot be read: the
    // editor is then unchanged.
    private bool ShowEditorOf(uint id, Tab tab, bool newImage)
    {
        if (!ReadImageFacts().TryGetValue(id, out ImageFacts? facts))
        {
            Notice.Error("Edit of the image", "This image is not in the project.", NothingChanged, "Select another image.");
            return false;
        }
        string operation = "Edit of \"" + facts.Name + "\"";
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingChanged,
                "Fix the project file, then edit again.");
            return false;
        }

        (int Type, int Mode) current = CurrentChoice(jobs, facts);
        _edited = new EditedImage(facts, current, ProjectKey());
        _replacement = null;
        _replaceProblem = null;
        _choosing = false;
        _dirty = false;
        _tab = tab;
        _editingNew = newImage;
        _previewSource = null;
        _rules = JobsEntry.AnchoredRulesOf(Session, id);
        _geometry = JobsEntry.ImageGeometryOf(Session, id);
        _adjustments = JobsEntry.ImageAdjustmentsOf(Session, id);
        Quietly(() =>
        {
            EditNameBox.Text = facts.Name;
            EditTypeBox.SelectedIndex = current.Type == TypeSolidShapes ? 0 : 1;
        });
        ShowAnchoredChoices(id, TypeToken(current.Type), newImage ? null : (_rules?.Fill.Placement ?? NoAnchoredFill));
        ShowCustomisation();
        ShowAnchored();
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
        ApplyEditorState();
        RefreshPreview();
        return true;
    }

    // Shows the editor of the image `id` as the project holds it now: its name may have changed.
    private void ReopenEditor(uint id, Tab tab)
    {
        if (!ShowEditorOf(id, tab, newImage: false))
            ShowList();
    }

    // The list is the first view; the editor replaces it.
    public void ShowList()
    {
        _edited = null;
        _replacement = null;
        _replaceProblem = null;
        _resetNotice = null;
        _firstRunCount = null;
        _editingNew = false;
        _previewSource = null;
        _dirty = false;
        EditorScroll.Visibility = Visibility.Collapsed;
        ListScroll.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
    }

    // The editor closes when the project is another one, or when the image it shows is no longer in the project.
    private void CloseEditorIfGone()
    {
        if (_edited is { } edited && !_working
            && (ProjectKey() != edited.ProjectKey || !Session.Items(Native.KindImage).Contains(edited.Facts.Id)))
            ShowList();
    }

    // Shows the list. The first image of a new project then opens the section of the first-run flow (FirstRunFlow), after OK
    // and after Back alike.
    private void CloseEditorToList()
    {
        int? firstRun = _firstRunCount;
        ShowList();
        if (firstRun is int countBefore && ShellWindow.Current is { } shell)
            shell.ContinueFirstRun(FirstRunObject.Image, countBefore);
    }

    // The title returns to the list (ISubWindowTab). It saves a new image as OK does, with its anchored choice, and leaves an image
    // of the list without saving. A new image with no anchored choice keeps the editor open: its reason is shown.
    public async Task ReturnToMainAsync()
    {
        if (_working)
            return;
        if (_editingNew)
            await SaveEditorAsync();
        else if (ChoiceRefusal(ChoiceUnset) == null)
            CloseEditorToList();
    }

    // The sub-window of the page header: the editor of a new image is Import image, the editor of an image of the list is Edit.
    public string? SubWindowName =>
        EditorScroll.Visibility != Visibility.Visible ? null : _editingNew ? ImportLabel : EditLabel;

    // The state of the controls follows the reason editing is blocked (read-only project, another operation), and the
    // problem shown is the first reason the editor cannot be saved. OK stays disabled while a problem holds.
    private void ApplyEditorState()
    {
        string? reason = Blocked();
        string? nameProblem = NameProblem(EditNameBox.Text);
        string? choiceProblem = ChoiceRefusal(ChoiceUnset) ?? AnchoredProblem();
        string? saveProblem = nameProblem ?? choiceProblem;
        SetTextOrCollapse(EditProblemText, nameProblem ?? _replaceProblem ?? choiceProblem ?? string.Empty);
        SetTextOrCollapse(EditNoticeText, _resetNotice ?? string.Empty);
        SetTextOrCollapse(EditImageText, _replacement == null ? string.Empty : "New image: " + _replacement.FileName);

        EditNameBox.IsEnabled = reason == null;
        EditTypeBox.IsEnabled = reason == null;
        EditReplaceButton.IsEnabled = reason == null && !_choosing;
        RemoveImageButton.IsEnabled = RemoveImageEnabled(reason != null);
        AutomationProperties.SetHelpText(RemoveImageButton, reason ?? string.Empty);
        foreach (Control control in CustomisationControls())
            control.IsEnabled = reason == null;
        ThresholdSlider.IsEnabled = reason == null && ThresholdCheck.IsChecked == true;
        foreach (Control control in AnchoredControls())
            control.IsEnabled = reason == null;

        EditSaveButton.IsEnabled = reason == null && !_choosing && saveProblem == null;
        AutomationProperties.SetHelpText(EditSaveButton, reason ?? saveProblem ?? string.Empty);
        ShowSubTab();
    }

    // The sub-tab shown: its panel is visible and its tab is selected.
    private void ShowSubTab()
    {
        SourcePanel.Visibility = VisibleIf(_tab == Tab.Source);
        CustomisationPanel.Visibility = VisibleIf(_tab == Tab.Customisation);
        AnchoredPanel.Visibility = VisibleIf(_tab == Tab.Anchored);
        Quietly(() => EditTabBar.SelectedItem = _tab switch
        {
            Tab.Customisation => TabCustomisation,
            Tab.Anchored => TabAnchored,
            _ => TabSource,
        });
    }

    private void EditTabBar_SelectionChanged(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (!_quiet && _edited != null && sender.SelectedItem is SelectorBarItem { Tag: string tag }
            && int.TryParse(tag, NumberStyles.None, CultureInfo.InvariantCulture, out int number))
        {
            _tab = (Tab)number;
            ApplyEditorState();
        }
    }

    // Shows the text, or collapses the block when the text is empty, so that an empty block takes no space.
    private static void SetTextOrCollapse(TextBlock block, string text)
    {
        block.Text = text;
        block.Visibility = text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    private void EditName_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_quiet || _edited == null)
            return;
        _dirty = true;
        ApplyEditorState();
    }

    // The type decides which anchored fills are allowed: the fill list follows the type in the box, not the saved one.
    private void EditType_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited is not { } edited)
            return;
        _dirty = true;
        ShowAnchoredChoices(edited.Facts.Id, TypeToken(TagOf(EditTypeBox)), CurrentFill());
        ApplyEditorState();
    }

    // ---- replacing the image ----

    private async void EditReplace_Click(object sender, RoutedEventArgs e)
    {
        EditedImage? edited = _edited;
        if (edited == null || _choosing)
            return;
        _choosing = true;
        ApplyEditorState();
        try
        {
            string? path = await Pickers.PickOpenFileAsync(WindowHandle(), ImageExtensions());
            if (path == null || !ReferenceEquals(_edited, edited))
                return;
            string file = System.IO.Path.GetFileName(path);
            try
            {
                DecodedImage image = await Images.DecodeFileAsync(path);
                (int Type, int Mode) detected = await Images.DetectAsync(image.Image);
                if (!ReferenceEquals(_edited, edited))
                    return;
                _replacement = new ChosenImage(image, file, detected.Mode);
                _dirty = true;
                _replaceProblem = null;
                EditTypeBox.SelectedIndex = detected.Type == TypeSolidShapes ? 0 : 1;
                RefreshPreview();
            }
            catch (ImageException ex)
            {
                if (ReferenceEquals(_edited, edited))
                    _replaceProblem = ex.Message + " The image keeps its current file.";
            }
        }
        finally
        {
            _choosing = false;
            if (_edited != null)
                ApplyEditorState();
        }
    }

    // Removes the image of the editor. The dependents dialog asks first. The editor closes with the image.
    private async void RemoveImage_Click(object sender, RoutedEventArgs e)
    {
        if (_edited is { } edited)
            await RemoveImageAsync(edited.Facts.Id, edited.Facts.Name);
    }

    // ---- saving ----

    // OK stores what the person changed. The editor closes, unless a type change reset the anchored fill: then it stays open
    // on Anchored nails with the notice. The first-run flow of a new image continues once its editor closes.
    private async void EditSave_Click(object sender, RoutedEventArgs e) => await SaveEditorAsync();

    // Stores the editor and closes it, as OK does. The editor stays open when a value is refused or a type change resets the anchored fill.
    private async Task SaveEditorAsync()
    {
        if (_edited is not { } edited || _choosing || Blocked() != null || ChoiceUnset)
            return;
        if (!await StoreEditorAsync(edited))
            return;
        if (_resetNotice != null)
        {
            ReopenEditor(edited.Facts.Id, Tab.Anchored);
            return;
        }
        CloseEditorToList();
    }

    // Stores what the person changed in the editor of `edited`, with the page busy. True when the editor can close.
    private async Task<bool> StoreEditorAsync(EditedImage edited)
    {
        _working = true;
        _resetNotice = null;
        Refresh(null);
        try
        {
            return await SaveEditAsync(edited, CurrentEditChoice());
        }
        finally
        {
            _working = false;
            Refresh(edited.Facts.Id);
        }
    }

    private EditChoice CurrentEditChoice() => new EditChoice(EditNameBox.Text.Trim(), TagOf(EditTypeBox), _replacement);

    private static int TagOf(ComboBox box) => (int)((ComboBoxItem)box.SelectedItem).Tag;

    // Stores the changes of the editor in the order of the class comment. True when the editor can close (nothing to store,
    // or stored). False keeps the editor open, with the reason shown.
    private async Task<bool> SaveEditAsync(EditedImage edited, EditChoice choice)
    {
        if (!_dirty)
            return true;
        string operation = "Edit of \"" + edited.Facts.Name + "\"";
        return await SaveImageAsync(edited, choice, operation)
            && await SaveAnchoredAsync(edited.Facts.Id, operation)
            && await SaveTypeAsync(edited, choice, operation)
            && await SaveCustomisationAsync(edited.Facts.Id, operation);
    }

    // Stores the name, the file and the colour mode of the image. True when they are stored, or nothing of them changed.
    private async Task<bool> SaveImageAsync(EditedImage edited, EditChoice choice, string operation)
    {
        ImageFacts facts = edited.Facts;
        bool renamed = choice.Name != facts.Name;
        int mode = choice.Replacement?.Mode ?? edited.Current.Mode;
        string colorMode = ColorModeOf((choice.Type, mode));
        if (choice.Replacement == null && !renamed && colorMode == facts.ColorMode)
            return true;

        // From here on the image is known by its new name: the item the core stores carries it.
        ImageFacts target = facts with { Name = choice.Name };
        SessionResult changed;
        try
        {
            changed = await ChangeImageAsync(target, choice, colorMode, "Change \"" + facts.Name + "\"");
        }
        catch (ImageException ex)
        {
            Notice.Error(operation, ex.Message, NothingChanged, "Choose another image.");
            return false;
        }
        if (changed.Cancelled)
            return false;
        if (!changed.Succeeded)
            return Refused(changed, null, operation, changed.Unchanged, "Try again.");
        return choice.Replacement == null || await StoreModeAsync(facts.Id, mode, operation);
    }

    // Stores the colour mode of a replaced image in compute.json. The type stored stays as it is: the type is set by the core
    // (SaveTypeAsync), after the anchored rules.
    private static async Task<bool> StoreModeAsync(uint id, int mode, string operation)
    {
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.",
                "The image is changed, but its compute parameters are not.", "Fix the project file, then edit again.");
            return false;
        }
        JsonObject next = (JsonObject)jobs.DeepClone();
        SetAdjustments(next, id, null, ModeToken(mode));
        if (next.ToJsonString() == jobs.ToJsonString())
            return true;
        SessionResult stored = await StoreJobsAsync(next);
        return stored.Succeeded
            || Refused(stored, null, operation, "The image is changed, but its compute parameters are not.", "Try again.");
    }

    // Stores the type of the image through the core, which sets a fill the new type forbids to Edge. The reset is shown on
    // Anchored nails. True when the type is stored, or unchanged.
    private async Task<bool> SaveTypeAsync(EditedImage edited, EditChoice choice, string operation)
    {
        if (choice.Type == edited.Current.Type)
            return true;
        uint id = edited.Facts.Id;
        string type = TypeToken(choice.Type);
        (SessionResult result, string? problem, string? resetFrom) = await JobsEntry.SetImageTypeAsync(Session, id, type);
        if (!result.Succeeded)
            return Refused(result, problem, operation, result.Unchanged, "Try again.");
        if (resetFrom != null)
            ShowFillReset(id, type, resetFrom);
        return true;
    }

    // Shows why a store failed, and returns false: the editor stays open.
    private static bool Refused(SessionResult result, string? problem, string operation, string unchanged, string nextStep)
    {
        Notice.Error(operation, problem ?? result.Reason, unchanged, nextStep);
        return false;
    }

    // ---- leaving the tab (IEditorTab, Navigation.cs) ----

    // The tab is left with the editor open: what was changed is stored first, and the editor then shows the image as the
    // project holds it. True when the tab can be left: nothing to store, or stored. False keeps the editor and its input, and the
    // reason is shown. Import adds an image without an editor, so this page has no element to add.
    public bool EditorOpen => _edited != null;

    public async Task<bool> TryLeaveEditorAsync()
    {
        EditedImage? edited = _edited;
        if (edited == null)
            return true;
        string? refusal = ChoiceRefusal(ChoiceUnset) ?? EditorLeave.RefusalOf(_dirty, NameProblem(EditNameBox.Text) ?? AnchoredProblem(),
                                                                              Blocked() ?? (_choosing ? BusyReason : null));
        if (refusal != null)
        {
            Notice.Error("Edit of \"" + edited.Facts.Name + "\"", refusal, NothingChanged,
                         "Correct the value or the choice, or wait for the operation to end, then leave the tab again.");
            return false;
        }
        if (!await StoreEditorAsync(edited))
            return false;
        _firstRunCount = null;
        ReopenEditor(edited.Facts.Id, _resetNotice == null ? _tab : Tab.Anchored);
        return true;
    }

    // The type and the mode the project keeps for the image. When compute.json has none (a project made elsewhere),
    // they come from the colour mode of the image: black and white is a solid-shapes image.
    private static (int Type, int Mode) CurrentChoice(JsonObject jobs, ImageFacts facts)
    {
        string? type = Token(jobs, facts.Id, "type");
        string? mode = Token(jobs, facts.Id, "mode");
        int typeValue = type == null ? (facts.ColorMode == "bw" ? TypeSolidShapes : TypePhotograph)
                                     : type == "solid_shapes" ? TypeSolidShapes : TypePhotograph;
        int modeValue = mode == null ? (facts.ColorMode == "color" ? ModeColor : ModeGray)
                                     : mode == "gray" ? ModeGray : ModeColor;
        return (typeValue, modeValue);
    }

    // Replaces the image (the one chosen, else the current one with its new colour mode) through the dependents
    // dialog. Throws ImageException when the replacement cannot be encoded.
    private async Task<SessionResult> ChangeImageAsync(ImageFacts facts, EditChoice choice, string colorMode,
                                                         string description)
    {
        uint id = facts.Id;
        DecodedImage? image = choice.Replacement?.Image;
        if (image == null)
        {
            if (facts.Width <= 0 || facts.Height <= 0)
                return SessionResult.Fail(Native.ErrInvalidItem, "The size of this image cannot be read.", NothingChanged);
            string itemJson = ImageJson(facts.Name, colorMode, (int)facts.Width, (int)facts.Height);
            return await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindImage, id, itemJson, confirm),
                Native.KindImage, id, DependentsChange.Change, description);
        }

        byte[] target = await Images.EncodePngAsync(image.Image);
        byte[] thumbnail = await Images.MakeStoredThumbnailPngAsync(image.Image);
        string json = ImageJson(facts.Name, colorMode, image.Image.Width, image.Image.Height);
        // The thumbnail and the source are kept inside the edit, before the session tells the pages that it changed.
        return await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) =>
            {
                int code = ReplaceImage(editor, id, json, image.Source, target, thumbnail, confirm);
                if (code == 0)
                {
                    Session.StageImageThumbnail(id, thumbnail);
                    Session.StageImageSource(id, image.Source);
                }
                return code;
            },
            Native.KindImage, id, DependentsChange.Change, description);
    }

    private static unsafe int ReplaceImage(nint editor, uint id, string json, byte[] source, byte[] target,
                                           byte[] thumbnail, int confirm)
    {
        fixed (byte* sourcePointer = source)
        fixed (byte* targetPointer = target)
        fixed (byte* thumbnailPointer = thumbnail)
            return Native.EditorReplaceImage(editor, id, json, sourcePointer, (nuint)source.Length, targetPointer,
                                             (nuint)target.Length, thumbnailPointer, (nuint)thumbnail.Length, confirm);
    }
}
