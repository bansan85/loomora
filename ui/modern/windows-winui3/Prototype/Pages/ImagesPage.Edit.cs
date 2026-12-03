// The edit of a picture of the Images page: a click on its row (or the Edit item of its "…" menu) opens a dialog with
// the name, the picture, its type and its mode. The person renames the image, changes the type or the mode, or
// replaces the picture with another file (Replace image: the new picture is decoded and detected at once, and its
// detected type and mode fill the two fields, which can still be changed). Save stores what changed: the replacement
// goes through loomora_editor_replace_image, a new name or colour mode through loomora_editor_replace_item, both
// through the dependents dialog (a new name never asks; results that use the picture are removed after the person
// confirms a new colour mode or picture); the type and the mode go to compute.json (ADR 0025). Cancel changes nothing.
using System;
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

    // The ids of the edit dialog (tests/ui/automation-ids.md, Images).
    private const string EditTypeId = "images.edit-type-combo";
    private const string EditModeId = "images.edit-mode-combo";
    private const string EditNameId = "images.edit-name-box";
    private const string EditProblemId = "images.edit-problem-text";
    private const string EditImageTextId = "images.edit-image-text";
    private const string EditReplaceId = "images.edit-replace-button";
    private const string EditSaveId = "images.edit-save-button";
    private const string EditCancelId = "images.edit-cancel-button";

    // The limit of the core for the name of an item (kMaxNameBytes, core/src/format/model/common.hpp), in UTF-8 bytes.
    private const int MaxNameBytes = 256;

    // What the person chose in the edit dialog: the name (trimmed, never empty), the type and the mode, and the picture
    // that replaces the current one (null when the picture stays).
    private sealed record EditChoice(string Name, int Type, int Mode, DecodedPicture? Replacement, string? ReplacementFile);

    // A click on a row (or the Enter key on it) opens the edit dialog of that picture.
    private async void ImageList_ItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is ImageItem image)
            await EditImageAsync(image);
    }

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

    private async Task EditImageAsync(ImageItem image)
    {
        if (Blocked() != null)
            return;
        _working = true;
        Refresh(null);
        try
        {
            await EditAsync(image);
        }
        finally
        {
            _working = false;
            Refresh(image.Id);
        }
    }

    private async Task EditAsync(ImageItem image)
    {
        string operation = "Edit of \"" + image.Name + "\"";
        if (!ReadImageFacts().TryGetValue(image.Id, out ImageFacts? facts))
        {
            Notice.Error(operation, "This image is not in the project.", NothingChanged, "Select another image.");
            return;
        }
        JsonObject? before = JobsBase(out string? problem);
        if (before == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.", NothingChanged,
                "Fix the project file, then edit again.");
            return;
        }

        (int Type, int Mode) current = CurrentChoice(before, facts);
        EditChoice? choice = await AskEditAsync(facts.Name, current);
        if (choice == null)
            return;
        bool renamed = choice.Name != facts.Name;
        if (choice.Replacement == null && (choice.Type, choice.Mode) == current && !renamed)
            return;

        // From here on the image is known by its new name: the item the core stores carries it.
        ImageFacts target = facts with { Name = choice.Name };
        string colorMode = ColorModeOf((choice.Type, choice.Mode));
        if (choice.Replacement != null || colorMode != facts.ColorMode || renamed)
        {
            SessionResult changed;
            try
            {
                changed = await ChangePictureAsync(target, choice, colorMode, "Change \"" + facts.Name + "\"");
            }
            catch (PictureException ex)
            {
                Notice.Error(operation, ex.Message, NothingChanged, "Choose another picture.");
                return;
            }
            if (changed.Cancelled)
                return;
            if (!changed.Succeeded)
            {
                Notice.Error(operation, changed.Reason, changed.Unchanged, "Try again.");
                return;
            }
        }
        await StoreChoiceAsync(target, choice, operation);
    }

    // The type and the mode the project keeps for the picture. When compute.json has none (a project made elsewhere),
    // they come from the colour mode of the picture: black and white is a solid-shapes picture.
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

    // Replaces the picture (the one chosen, else the current one with its new colour mode) through the dependents
    // dialog. Throws PictureException when the replacement cannot be encoded.
    private async Task<SessionResult> ChangePictureAsync(ImageFacts facts, EditChoice choice, string colorMode,
                                                         string description)
    {
        uint id = facts.Id;
        DecodedPicture? picture = choice.Replacement;
        if (picture == null)
        {
            if (facts.Width <= 0 || facts.Height <= 0)
                return SessionResult.Fail(Native.ErrInvalidItem, "The size of this picture cannot be read.", NothingChanged);
            string itemJson = ImageJson(facts.Name, colorMode, (int)facts.Width, (int)facts.Height);
            return await DependentsDialog.EditAsync(XamlRoot, Session,
                (editor, confirm) => Native.EditorReplaceItem(editor, Native.KindImage, id, itemJson, confirm),
                Native.KindImage, id, DependentsChange.Change, description);
        }

        byte[] target = await Pictures.EncodePngAsync(picture.Image);
        byte[] thumbnail = await Pictures.MakeThumbnailPngAsync(picture.Image);
        string json = ImageJson(facts.Name, colorMode, picture.Image.Width, picture.Image.Height);
        // The thumbnail and the source are kept inside the edit, before the session tells the pages that it changed.
        return await DependentsDialog.EditAsync(XamlRoot, Session,
            (editor, confirm) =>
            {
                int code = ReplaceImage(editor, id, json, picture.Source, target, thumbnail, confirm);
                if (code == 0)
                {
                    Session.StageImageThumbnail(id, thumbnail);
                    Session.StageImageSource(id, picture.Source);
                }
                return code;
            },
            Native.KindImage, id, DependentsChange.Change, description);
    }

    // Keeps the type and the mode in compute.json, read again now: the picture change above has pruned nothing, but
    // the entry is the one the project holds after it.
    private async Task StoreChoiceAsync(ImageFacts facts, EditChoice choice, string operation)
    {
        JsonObject? jobs = JobsBase(out string? problem);
        if (jobs == null)
        {
            Notice.Error(operation, problem ?? "The compute parameters cannot be read.",
                "The picture is changed; its type and mode are not.", "Fix the project file, then edit again.");
            return;
        }
        string type = TypeToken(choice.Type);
        string mode = ModeToken(choice.Mode);
        JsonObject next = Pruned(jobs, Session.Items(Native.KindImage));
        SetAdjustments(next, facts.Id, type, mode);
        if (next.ToJsonString() != jobs.ToJsonString())
        {
            SessionResult stored = await StoreJobsAsync(next);
            if (!stored.Succeeded)
            {
                Notice.Error(operation, stored.Reason, "The picture is changed; its type and mode are not.",
                    "Try again.");
                return;
            }
        }
        string what = choice.ReplacementFile == null ? "is" : "now uses \"" + choice.ReplacementFile + "\" and is";
        ShellWindow.Current?.Notify("\"" + facts.Name + "\" " + what + " " + TypeText(type) + ", " + ModeText(mode)
                                    + ". Save the project to keep it.");
    }

    // ---- the dialog ----

    // Shows the name, the picture, its type and its mode, and lets the person change them or replace the picture. Save
    // stays disabled while the name is refused (NameProblem) or a picture is being chosen. Null when cancelled.
    private async Task<EditChoice?> AskEditAsync(string name, (int Type, int Mode) current)
    {
        DecodedPicture? replacement = null;
        string? replacementFile = null;
        string? replaceProblem = null;
        bool choosing = false;

        var nameBox = new TextBox { Header = "Name", Text = name, MinWidth = 260 };
        AutomationProperties.SetAutomationId(nameBox, EditNameId);
        AutomationProperties.SetName(nameBox, "Name");

        var imageText = new TextBlock { Text = name, TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center };
        AutomationProperties.SetAutomationId(imageText, EditImageTextId);
        AutomationProperties.SetName(imageText, "Image");

        var replaceButton = new Button { Content = "Replace image…" };
        AutomationProperties.SetAutomationId(replaceButton, EditReplaceId);
        AutomationProperties.SetName(replaceButton, "Replace image");
        AutomationProperties.SetHelpText(replaceButton, "Chooses another picture (PNG, JPEG or WebP) for this image.");

        var imageRow = new Grid { ColumnSpacing = 12 };
        imageRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        imageRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        imageRow.Children.Add(imageText);
        Grid.SetColumn(replaceButton, 1);
        imageRow.Children.Add(replaceButton);

        var typeBox = new ComboBox { Header = "Picture type", MinWidth = 260 };
        typeBox.Items.Add(new ComboBoxItem { Content = "Solid shapes", Tag = TypeSolidShapes });
        typeBox.Items.Add(new ComboBoxItem { Content = "Photograph", Tag = TypePhotograph });
        typeBox.SelectedIndex = current.Type == TypeSolidShapes ? 0 : 1;
        AutomationProperties.SetAutomationId(typeBox, EditTypeId);
        AutomationProperties.SetName(typeBox, "Picture type");

        var modeBox = new ComboBox { Header = "Mode", MinWidth = 260 };
        modeBox.Items.Add(new ComboBoxItem { Content = "Gray levels", Tag = ModeGray });
        modeBox.Items.Add(new ComboBoxItem { Content = "Colour", Tag = ModeColor });
        modeBox.SelectedIndex = current.Mode == ModeGray ? 0 : 1;
        AutomationProperties.SetAutomationId(modeBox, EditModeId);
        AutomationProperties.SetName(modeBox, "Mode");

        // Always in the tree (empty when there is no problem), so that a test can read it back.
        var problem = new TextBlock
        {
            TextWrapping = TextWrapping.Wrap,
            Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["SystemFillColorCriticalBrush"],
        };
        AutomationProperties.SetAutomationId(problem, EditProblemId);
        AutomationProperties.SetLiveSetting(problem, Microsoft.UI.Xaml.Automation.Peers.AutomationLiveSetting.Polite);

        var body = new StackPanel { Spacing = 12 };
        body.Children.Add(new TextBlock
        {
            Text = "Rename the image, change the picture type or the mode, or replace the image. A new picture brings the type and the mode detected for it.",
            TextWrapping = TextWrapping.Wrap,
        });
        body.Children.Add(nameBox);
        body.Children.Add(imageRow);
        body.Children.Add(typeBox);
        body.Children.Add(modeBox);
        body.Children.Add(problem);

        var dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Title = "Edit \"" + name + "\"",
            Content = body,
            PrimaryButtonText = "Save",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };

        // The problem shown (the name's first, then the replacement's) and the state of Save follow the fields.
        void ApplyDialogState()
        {
            string? nameProblem = NameProblem(nameBox.Text);
            problem.Text = nameProblem ?? replaceProblem ?? string.Empty;
            dialog.IsPrimaryButtonEnabled = nameProblem == null && !choosing;
        }
        nameBox.TextChanged += (sender, e) => ApplyDialogState();

        replaceButton.Click += async (sender, e) =>
        {
            replaceButton.IsEnabled = false;
            choosing = true;
            ApplyDialogState();
            try
            {
                string? path = await Pickers.PickOpenFileAsync(WindowHandle(), PictureExtensions());
                if (path == null)
                    return;
                string file = System.IO.Path.GetFileName(path);
                try
                {
                    DecodedPicture picture = await Pictures.DecodeFileAsync(path);
                    (int Type, int Mode) detected = await Pictures.DetectAsync(picture.Image);
                    replacement = picture;
                    replacementFile = file;
                    imageText.Text = name + " (replaced by " + file + ")";
                    typeBox.SelectedIndex = detected.Type == TypeSolidShapes ? 0 : 1;
                    modeBox.SelectedIndex = detected.Mode == ModeGray ? 0 : 1;
                    replaceProblem = null;
                }
                catch (PictureException ex)
                {
                    replaceProblem = ex.Message + " The image keeps its current picture.";
                }
            }
            finally
            {
                replaceButton.IsEnabled = true;
                choosing = false;
                ApplyDialogState();
            }
        };

        // The buttons are parts of the dialog template: they are named once they exist (as the dependents dialog does).
        void NameButtons()
        {
            UnsavedPrompt.Name(dialog, "PrimaryButton", EditSaveId, "Save");
            UnsavedPrompt.Name(dialog, "CloseButton", EditCancelId, "Cancel");
        }
        void NameWhenBuilt(object? sender, object args)
        {
            NameButtons();
            if (UnsavedPrompt.HasId(dialog, "PrimaryButton", EditSaveId)
                && UnsavedPrompt.HasId(dialog, "CloseButton", EditCancelId))
                dialog.LayoutUpdated -= NameWhenBuilt;
        }
        dialog.Opened += (sender, args) => NameButtons();
        dialog.LayoutUpdated += NameWhenBuilt;

        if (await dialog.ShowAsync() != ContentDialogResult.Primary)
            return null;
        return new EditChoice(nameBox.Text.Trim(), (int)((ComboBoxItem)typeBox.SelectedItem).Tag,
                              (int)((ComboBoxItem)modeBox.SelectedItem).Tag, replacement, replacementFile);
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
