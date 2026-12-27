// The editor of an image of the Images page. A click on a row, or the Edit item of its "…" menu, replaces the list with
// the editor, in the page itself (as the Supports page does). The image stays on the left on every sub-tab. The editor has
// three sub-tabs: Source (the name, the image file, the type), Customisation (ImagesPage.Customisation.cs) and Anchored
// nails (ImagesPage.Anchored.cs). Each change is stored when its control commits it (Enter, lost focus, a toggle, a
// selection, the release of a slider), in the order of the changes (CommitAsync). A refused value is not stored: its
// reason is shown and the control keeps the value. There is no OK.
// "+" opens the editor of the new image on Anchored nails with no fill chosen (spec 014 FR-010). The editor is left as before.
// The title returns to the list, and so does a tab change that leaves the page. Both store the commits that wait first.
using System;
using System.Collections.Generic;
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
using Microsoft.UI.Xaml.Input;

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

    // The image chosen with Replace image: the decoded image, its file name, and the type and the mode detected for it.
    private sealed record ChosenImage(DecodedImage Image, string FileName, int Type, int Mode);

    // What the person chose in the editor: the name (trimmed, never empty), the type, and the image that replaces
    // the current one (null when the image stays).
    private sealed record EditChoice(string Name, int Type, ChosenImage? Replacement);

    // The image the editor shows: what the project held for it when the editor was opened (the name and size, the type
    // and the mode), and the project it belongs to.
    private sealed record EditedImage(ImageFacts Facts, (int Type, int Mode) Current, string ProjectKey);

    // The image being edited; null while the list is shown.
    private EditedImage? _edited;

    // The reason the last Replace image was refused, the file name of the image that replaced the last one, and whether the
    // picker is open.
    private string? _replaceProblem;
    private string? _replacedFile;
    private bool _choosing;

    // The stores of the editor, one after the other: a change is stored after the changes made before it.
    private readonly SerialWork _stores = new SerialWork();

    // The sub-tab shown.
    private Tab _tab = Tab.Source;

    // True while the page sets the controls from the editor's state: the events of the controls change nothing.
    private bool _quiet;

    // The notice of a type change that reset the anchored fill. Null when there is none.
    private string? _resetNotice;

    // True while the editor shows an image added by "+" (ShowEditorOf with newImage). It sets the title to Import image.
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
        // The decimal spin steps of the nail diameter and the minimum distance (SpinStep).
        SpinStep.Attach(DiameterBox, 0.1m, Anchored_ValueChanged);
        SpinStep.Attach(MinDistanceBox, 0.1m, Anchored_ValueChanged);
        // Wired in code, after the XAML is loaded: a handler set in the XAML runs while the groups are being
        // created, when the other group does not exist yet (its IsExpanded="True" would throw on load).
        NailsSection.Expanding += AnchoredGroup_Expanding;
        FillOptionsSection.Expanding += AnchoredGroup_Expanding;
        AnchoredSetBox.Loaded += (_, _) => HookSetNameBox();
        WireSliders();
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

    // The editor opens on Source, for a new image as for an image of the list.
    internal static Tab StartTab() => Tab.Source;

    private static Visibility VisibleIf(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;

    // ---- the two views ----

    // Opens the editor on an image of the list. Nothing opens while editing is blocked. The project editor is opened first: the anchored
    // nail sets are read from it (JobsEntry.AnchoredSetsOf), and a project opened from its file has none until its first edit. When it
    // cannot be opened (a light project), the editor opens with the reason shown, and its sets are not listed.
    private async void OpenEditor(ImageItem image)
    {
        if (Blocked() != null)
            return;
        _resetNotice = null;
        _setId = null;
        SessionResult ensured = await Session.EnsureEditorAsync();
        if (!ensured.Succeeded)
            Notice.Error("Edit of \"" + image.Name + "\"", ensured.Reason, "The anchored nail sets of the image are not listed.",
                         "Open the full project to see them.");
        ShowEditorOf(image.Id, StartTab(), newImage: false);
    }

    // Opens the editor of the image `id` as the project holds it now, on `tab`: the Fill list and the groups of its fill are laid out
    // for it. False, with the reason shown, when the image or the compute parameters of the project cannot be read: the editor is
    // then unchanged.
    private bool ShowEditorOf(uint id, Tab tab, bool newImage)
    {
        EditedImage? edited = LoadEditorOf(id, tab, newImage);
        if (edited == null)
            return false;
        ShowAnchoredSetLayout();
        ListScroll.Visibility = Visibility.Collapsed;
        EditorScroll.Visibility = Visibility.Visible;
        ShellWindow.Current?.RefreshHeader();
        ShowEditorValues(edited.Facts);
        return true;
    }

    // Reads the image `id` and its compute parameters into the editor: the image, its type and mode, the anchored rules, the geometry,
    // the adjustments, and the name and the type boxes. Null, with the reason shown, when they cannot be read.
    private EditedImage? LoadEditorOf(uint id, Tab tab, bool newImage)
    {
        if (!ReadImageFacts().TryGetValue(id, out ImageFacts? facts))
        {
            Notice.Error("Edit of the image", "This image is not in the project.", NothingChanged, "Select another image.");
            return null;
        }
        string operation = "Edit of \"" + facts.Name + "\"";
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingChanged,
                "Fix the project file, then edit again.");
            return null;
        }

        (int Type, int Mode) current = CurrentChoice(jobs, facts);
        var edited = new EditedImage(facts, current, ProjectKey());
        _edited = edited;
        _replaceProblem = null;
        _choosing = false;
        _tab = tab;
        _editingNew = newImage;
        // The sets of the image are read again. The chosen set stays when the image still holds it, else the first set is chosen.
        _sets = OwnSets(JobsEntry.AnchoredSetsOf(Session), id);
        if (_sets.All(set => set.Id != _setId))
            _setId = _sets.FirstOrDefault()?.Id;
        _rules = ChosenRules();
        _geometry = JobsEntry.ImageGeometryOf(Session, id);
        _adjustments = JobsEntry.ImageAdjustmentsOf(Session, id);
        Quietly(() =>
        {
            EditNameBox.Text = facts.Name;
            EditTypeBox.SelectedIndex = current.Type == TypeSolidShapes ? 0 : 1;
        });
        return edited;
    }

    // The values of the editor: its customisation, its anchored rules and its width, then the state of the controls and the preview.
    // A reload after a store runs this alone, so the Fill list and the groups keep their state.
    private void ShowEditorValues(ImageFacts facts)
    {
        ShowCustomisation();
        ShowAnchoredValues();
        ShowAnchoredSetNames();
        ShowWidth(facts);
        ApplyEditorState();
        RefreshPreview();
    }

    // Shows the editor of the image `id` as the project holds it now: its name may have changed. A type change that reset the fill
    // opens Anchored nails, with its notice, and lays out the new fill. Any other store refreshes the values only.
    private void ReopenEditor(uint id)
    {
        if (_resetNotice != null)
        {
            _tab = Tab.Anchored;
            if (!ShowEditorOf(id, _tab, _editingNew))
                ShowList();
            return;
        }
        if (LoadEditorOf(id, _tab, _editingNew) is { } edited)
            ShowEditorValues(edited.Facts);
        else
            ShowList();
    }

    // The list is the first view; the editor replaces it.
    public void ShowList()
    {
        _edited = null;
        _replaceProblem = null;
        _replacedFile = null;
        _resetNotice = null;
        _editingNew = false;
        _previewSource = null;
        SetStageImage(null, null, null);
        _anchoredShown = null;
        DrawAnchoredPreview();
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

    // The title returns to the list as a click on the tab does (EditorLeave.ReturnToListAsync): the stores that wait are done, and a
    // refused value keeps the editor open with its reason.
    public async Task ReturnToMainAsync()
    {
        if (_working)
            return;
        await EditorLeave.ReturnToListAsync(this);
    }

    // The sub-window of the page header: the editor of a new image is Import image, the editor of an image of the list is Edit.
    public string? SubWindowName =>
        EditorScroll.Visibility != Visibility.Visible ? null : _editingNew ? ImportLabel : EditLabel;

    // The reason the editor's controls are off: no project, a read-only project, or an import or removal of this page.
    // The session's busy flag is not a reason: a placement preview of the anchored nails sets it while it runs, and disabling
    // the focused control would lose the focus. The stores still wait behind the preview (they run one after the other) and are
    // refused while another operation holds the session (RunStoreAsync uses Blocked).
    internal static string? EditOffReason(bool hasProject, string? readOnlyReason, bool working) =>
        !hasProject ? NoProjectReason : readOnlyReason ?? (working ? BusyReason : null);

    // The state of the controls follows a read-only project, an import or removal of this page, or no project. The busy flag of
    // the session does not count (see EditOffReason). The problem shown is the first reason a change cannot be stored.
    private void ApplyEditorState()
    {
        string? reason = EditOffReason(Session.HasProject, ReadOnly.Reason(Session), _working);
        IReadOnlyList<string> users = UsersOfChosenSet();
        string? nameProblem = NameProblem(EditNameBox.Text);
        string? choiceProblem = AnchoredProblem();
        string? widthProblem = WidthProblem(WidthCmBox.Value);
        SetTextOrCollapse(EditProblemText, nameProblem ?? _replaceProblem ?? choiceProblem ?? widthProblem ?? string.Empty);
        SetTextOrCollapse(EditNoticeText, _resetNotice ?? string.Empty);
        SetTextOrCollapse(EditImageText, _replacedFile == null ? string.Empty : "New image: " + _replacedFile);
        SetTextOrCollapse(AnchoredSetNoteText, NeedsSetNote() ?? SetUsersNote(CurrentSetName(), users));

        EditNameBox.IsEnabled = reason == null;
        EditTypeBox.IsEnabled = reason == null;
        EditReplaceButton.IsEnabled = reason == null && !_choosing;
        foreach (Control control in CustomisationControls())
            control.IsEnabled = reason == null;
        ThresholdSlider.IsEnabled = reason == null && ThresholdCheck.IsChecked == true;
        AnchoredSetBox.IsEnabled = SetBoxEnabled(_sets.Count, reason);
        AnchoredAddSetButton.IsEnabled = reason == null;
        AnchoredRemoveSetButton.IsEnabled = reason == null && _setId != null;
        WidthCmBox.IsEnabled = reason == null;
        // A set that a String uses is read only, its fields included. Its name stays editable, as a fixed nail set that a String uses.
        foreach (Control control in AnchoredControls())
            control.IsEnabled = reason == null && users.Count == 0;
        ShowSubTab();
    }

    // The sub-tab shown: its panel is visible and its tab is selected.
    private void ShowSubTab()
    {
        SourcePanel.Visibility = VisibleIf(_tab == Tab.Source);
        CustomisationPanel.Visibility = VisibleIf(_tab == Tab.Customisation);
        AnchoredPanel.Visibility = VisibleIf(_tab == Tab.Anchored);
        ViewOptionsPanel.Visibility = VisibleIf(_tab == Tab.Anchored);
        WidthPanel.Visibility = VisibleIf(_tab == Tab.Anchored);
        ApplyViewOptions();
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
            RefreshAnchoredPreview();
        }
    }

    // Shows the text, or collapses the block when the text is empty, so that an empty block takes no space.
    private static void SetTextOrCollapse(TextBlock block, string text)
    {
        block.Text = text;
        block.Visibility = text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    // The name is shown as it is typed. Its problem is shown at once. It is stored when the box loses focus or Enter is pressed.
    private void EditName_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_quiet || _edited == null)
            return;
        ApplyEditorState();
    }

    private async void EditName_LostFocus(object sender, RoutedEventArgs e) => await CommitAsync(StoreNameAsync);

    private async void EditName_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (FieldGate.IsCommitKey(e.Key))
            await CommitAsync(StoreNameAsync);
    }

    // The type decides which anchored fills are allowed: the fill list follows the type in the box, not the saved one. The type
    // is stored when it is selected. A refused change leaves the type the image holds.
    private async void EditType_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_quiet || _edited == null)
            return;
        ShowAnchoredChoices(TypeToken(TagOf(EditTypeBox)), CurrentFill());
        ApplyEditorState();
        if (!await CommitAsync(StoreTypeAsync))
            ShowStoredType();
    }

    // Shows the type the image holds after a refused change: the type box and the Fill list follow it again.
    private void ShowStoredType()
    {
        if (_edited is not { } edited)
            return;
        Quietly(() => EditTypeBox.SelectedIndex = edited.Current.Type == TypeSolidShapes ? 0 : 1);
        ShowAnchoredChoices(TypeToken(edited.Current.Type), CurrentFill());
        ApplyEditorState();
    }

    // ---- replacing the image ----

    // The picked image is stored at once, with the type it is detected to have.
    private async void EditReplace_Click(object sender, RoutedEventArgs e)
    {
        EditedImage? edited = _edited;
        if (edited == null || _choosing)
            return;
        _choosing = true;
        ApplyEditorState();
        ChosenImage? chosen = null;
        try
        {
            string? path = await Pickers.PickOpenFileAsync(WindowHandle(), ImageExtensions());
            if (path == null || !IsEditing(edited))
                return;
            string file = System.IO.Path.GetFileName(path);
            try
            {
                DecodedImage image = await Images.DecodeFileAsync(path);
                (int Type, int Mode) detected = await Images.DetectAsync(image.Image);
                chosen = new ChosenImage(image, file, detected.Type, detected.Mode);
                _replaceProblem = null;
            }
            catch (ImageException ex)
            {
                if (IsEditing(edited))
                    _replaceProblem = ex.Message + " The image keeps its current file.";
            }
        }
        finally
        {
            _choosing = false;
            if (_edited != null)
                ApplyEditorState();
        }
        if (chosen is { } replacement)
            await CommitAsync(current => current.Facts.Id == edited.Facts.Id
                ? StoreReplacementAsync(current, replacement)
                : Task.FromResult(true));
    }

    // ---- storing as the person changes ----

    // True while `edited` is still the image of the editor. A store may end after the editor shows another view of the image.
    private bool IsEditing(EditedImage edited) =>
        _edited is { } now && now.Facts.Id == edited.Facts.Id && now.ProjectKey == edited.ProjectKey;

    // Stores one change of the editor for the image it shows. The stores run one after the other (_stores). A refused change is not
    // stored: its reason is shown and the control keeps the value. A stored change shows the project again, so that the next change
    // is measured against what the project holds.
    private Task<bool> CommitAsync(Func<EditedImage, Task<bool>> store) => _stores.Run(() => RunStoreAsync(store));

    // Waits for the stores that are queued before this call.
    private Task FlushStoresAsync() => _stores.Run(() => Task.FromResult(true));

    private async Task<bool> RunStoreAsync(Func<EditedImage, Task<bool>> store)
    {
        if (_edited is not { } edited)
            return true;
        string? reason = Blocked();
        if (reason != null)
        {
            Notice.Error("Edit of \"" + edited.Facts.Name + "\"", reason, NothingChanged,
                         "Wait for the operation to end, then change the value again.");
            ApplyEditorState();
            return false;
        }
        _resetNotice = null;
        _replacedFile = null;
        ApplyEditorState();
        bool stored;
        try
        {
            stored = await store(edited);
        }
        finally
        {
            Refresh(edited.Facts.Id);
        }
        if (stored && IsEditing(edited))
            ReopenEditor(edited.Facts.Id);
        return stored;
    }

    // Stores the name of the image when it is valid and changed. A refused name stays in the box, with its reason.
    private async Task<bool> StoreNameAsync(EditedImage edited)
    {
        if (NameProblem(EditNameBox.Text) != null)
            return false;
        string name = EditNameBox.Text.Trim();
        if (name == edited.Facts.Name)
            return true;
        return await SaveImageAsync(edited, new EditChoice(name, edited.Current.Type, null), "Edit of \"" + edited.Facts.Name + "\"");
    }

    // Stores the type of the image when the type box changed it.
    private Task<bool> StoreTypeAsync(EditedImage edited) =>
        SaveTypeAsync(edited, new EditChoice(edited.Facts.Name, TagOf(EditTypeBox), null), "Edit of \"" + edited.Facts.Name + "\"");

    // Stores the chosen file as the image, with its colour mode, then the type it detected (the core resets a fill the type forbids).
    private async Task<bool> StoreReplacementAsync(EditedImage edited, ChosenImage chosen)
    {
        string operation = "Edit of \"" + edited.Facts.Name + "\"";
        var choice = new EditChoice(edited.Facts.Name, chosen.Type, chosen);
        if (!await SaveImageAsync(edited, choice, operation))
            return false;
        _previewSource = null;
        _replacedFile = chosen.FileName;
        return await SaveTypeAsync(edited, choice, operation);
    }

    private static int TagOf(ComboBox box) => (int)((ComboBoxItem)box.SelectedItem).Tag;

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
        (SessionResult result, string? problem, IReadOnlyList<AnchoredReset> resets) =
            await JobsEntry.SetImageTypeAsync(Session, id, type);
        if (!result.Succeeded)
            return Refused(result, problem, operation, result.Unchanged, "Try again.");
        if (resets.Count > 0)
            ShowFillReset(id, type, resets);
        return true;
    }

    // Shows why a store failed, and returns false: the change is not stored.
    private static bool Refused(SessionResult result, string? problem, string operation, string unchanged, string nextStep)
    {
        Notice.Error(operation, problem ?? result.Reason, unchanged, nextStep);
        return false;
    }

    // ---- leaving the tab (IEditorTab, Navigation.cs) ----

    // The tab is left with the editor open. The stores that wait are done first. The name is checked (NameProblem), then the anchored
    // choice (AnchoredProblem): a refusal keeps the editor open with its reason. Otherwise the editor shows the image as the project holds it.
    // Import adds an image without an editor, so this page has no element to add.
    public bool EditorOpen => _edited != null;

    public async Task<bool> TryLeaveEditorAsync()
    {
        await FlushStoresAsync();
        if (_edited is not { } edited)
            return true;
        string? refusal = NameProblem(EditNameBox.Text) ?? AnchoredProblem();
        if (refusal != null)
        {
            Notice.Error("Edit of \"" + edited.Facts.Name + "\"", refusal, NothingChanged,
                         "Correct the value or the choice, then leave the tab again.");
            return false;
        }
        ReopenEditor(edited.Facts.Id);
        return true;
    }

    // Stores the typed values of the editor with the editor kept open: the width (its box takes the typed text first), the name, then the
    // anchored set name. A name, a width or an anchored value not valid stops the command with its reason shown, the same refusal as
    // TryLeaveEditorAsync. True when all are stored.
    public async Task<bool> CommitPendingAsync()
    {
        if (_edited is not { } edited)
            return true;
        FieldGate.TakeTypedText(WidthCmBox);
        string? problem = NameProblem(EditNameBox.Text) ?? WidthProblem(WidthCmBox.Value) ?? AnchoredProblem();
        if (problem != null)
        {
            Notice.Error("Edit of \"" + edited.Facts.Name + "\"", problem, NothingChanged, "Correct the value, then save again.");
            return false;
        }
        bool named = await CommitAsync(StoreNameAsync);
        bool sized = await CommitAsync(StoreWidthAsync);
        bool set = await CommitSetNameAsync();
        return EditorLeave.CommitsStored(new[] { named, sized, set });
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
            string itemJson = ImageJson(facts.Name, colorMode, (int)facts.Width, (int)facts.Height, facts.WidthCm);
            return await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindImage, id, itemJson, confirm),
                Native.KindImage, id, DependentsChange.Change, description);
        }

        byte[] target = await Images.EncodePngAsync(image.Image);
        byte[] thumbnail = await Images.MakeStoredThumbnailPngAsync(image.Image);
        string json = ImageJson(facts.Name, colorMode, image.Image.Width, image.Image.Height, facts.WidthCm);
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
