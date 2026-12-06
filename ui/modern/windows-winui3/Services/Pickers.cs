// Pickers of the UI. Select keeps the current choice of a ComboBox when the value is absent (used by
// the prototype pages). The file and folder pickers take the handle of the window that owns them
// (a WinUI 3 picker needs it) and return the chosen path, or null when the user cancels.
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Microsoft.UI.Xaml.Controls;
using Windows.Storage;
using Windows.Storage.Pickers;
using WinRT.Interop;

namespace Loomora.WinUI.Services;

internal static class Pickers
{
    // Selects the entry of the box whose text is the given one (plain strings or ComboBoxItem).
    public static void Select(ComboBox box, string text)
    {
        for (int i = 0; i < box.Items.Count; i++)
        {
            if (LabelOf(box.Items[i]) == text)
            {
                box.SelectedIndex = i;
                return;
            }
        }
    }

    // The text an entry is selected by: the Tag of a ComboBoxItem when it has one, else its content, else the string itself.
    private static string? LabelOf(object item) => item switch
    {
        ComboBoxItem { Tag: string tag } => tag,
        ComboBoxItem combo => combo.Content as string,
        _ => item as string,
    };

    // Open picker for one file; extensions are like ".loomora" (none means every file).
    public static async Task<string?> PickOpenFileAsync(nint windowHandle, IEnumerable<string> extensions)
    {
        if (UiTest.PickerHook.Intercept("open file", out string? scripted)) // --ui-test: answered by a `pick` step
            return scripted;
        FileOpenPicker picker = new() { SuggestedStartLocation = PickerLocationId.DocumentsLibrary };
        InitializeWithWindow.Initialize(picker, windowHandle);
        bool any = false;
        foreach (string extension in extensions)
        {
            picker.FileTypeFilter.Add(extension);
            any = true;
        }
        if (!any)
            picker.FileTypeFilter.Add("*");
        StorageFile? file = await picker.PickSingleFileAsync();
        return file?.Path;
    }

    // Save picker; `fileTypeName` is the label of the type, `extension` is like ".loomora".
    public static Task<string?> PickSaveFileAsync(nint windowHandle, string suggestedName,
                                                  string fileTypeName, string extension) =>
        PickSaveFileAsync(windowHandle, suggestedName, new[] { (fileTypeName, new[] { extension }) });

    // Save picker with several file types: each is a label and its extensions like ".txt"; the first type is the
    // default. The caller reads the extension of the returned file to tell the types apart.
    public static async Task<string?> PickSaveFileAsync(nint windowHandle, string suggestedName,
                                                        IReadOnlyList<(string Label, string[] Extensions)> types)
    {
        if (UiTest.PickerHook.Intercept("save file", out string? scripted))
            return scripted;
        FileSavePicker picker = new()
        {
            SuggestedStartLocation = PickerLocationId.DocumentsLibrary,
            SuggestedFileName = suggestedName,
        };
        foreach ((string label, string[] extensions) in types)
            picker.FileTypeChoices.Add(label, new List<string>(extensions));
        InitializeWithWindow.Initialize(picker, windowHandle);
        StorageFile? file = await picker.PickSaveFileAsync();
        return file?.Path;
    }

    // Folder picker.
    public static async Task<string?> PickFolderAsync(nint windowHandle)
    {
        if (UiTest.PickerHook.Intercept("folder", out string? scripted))
            return scripted;
        FolderPicker picker = new() { SuggestedStartLocation = PickerLocationId.DocumentsLibrary };
        picker.FileTypeFilter.Add("*");
        InitializeWithWindow.Initialize(picker, windowHandle);
        StorageFolder? folder = await picker.PickSingleFolderAsync();
        return folder?.Path;
    }
}
