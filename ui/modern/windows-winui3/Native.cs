// The C API of the C++11 backend (core/include/loomora.h) as seen from C#: P/Invoke generated at
// compile time by LibraryImport, no C++/CLI and no C++/WinRT. Strings are UTF-8 on the native side.
// This file only converts between UTF-16 (.NET) and UTF-8 (backend); it builds no greeting itself.
using System;
using System.Runtime.InteropServices;
using System.Text;

namespace Loomora.WinUI;

internal static unsafe partial class Native
{
    internal const uint ExpectedAbiVersion = 1; // LOOMORA_ABI_VERSION

    // loomora_* family and variant constants of loomora.h
    internal const int FamilyWindows = 1;
    internal const int UiModern = 2;
    internal const int CoreNative = 1;

    private const string Library = "loomora";

    [LibraryImport(Library, EntryPoint = "loomora_abi_version")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial uint AbiVersion();

    [LibraryImport(Library, EntryPoint = "loomora_greet")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial int GreetRaw(byte* input, nuint inputLength, byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_is_eol")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int IsEol(int family, int major, int minor);

    // The text is static and owned by the backend: it is read, never freed (hence the raw pointer).
    [LibraryImport(Library, EntryPoint = "loomora_eol_warning")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial nint EolWarningRaw();

    [LibraryImport(Library, EntryPoint = "loomora_build_compiler")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial nint BuildCompilerRaw();

    [LibraryImport(Library, EntryPoint = "loomora_probe_record")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial nuint ProbeRecordRaw(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string platformId, int uiVariant, int coreKind,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string input,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string displayedText, int displayed, uint displayMs,
        long rssKb, int eolWarningShown, [MarshalAs(UnmanagedType.LPUTF8Str)] string disabledFeatures,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string timestampUtc, byte* buffer, nuint capacity);

    // ---- the .loomora project C API (loomora_project.h), used by the project probe modes only ----
    // Handles (loomora_project*, loomora_report*) are opaque: nint. The callbacks (progress and
    // sink) are passed as native function pointers (nint); the sink comes from a delegate kept
    // alive by the caller for the length of the call.

    internal const int ErrIo = -10;                  // LOOMORA_ERR_IO
    internal const int ErrNoMemory = -16;            // LOOMORA_ERR_NO_MEMORY
    internal const int ErrTooLong = -1;              // LOOMORA_ERR_TOO_LONG
    internal const int ErrCapacity = -2;             // LOOMORA_ERR_CAPACITY
    internal const int ErrInvalid = -3;              // LOOMORA_ERR_INVALID
    internal const int ErrInternal = -4;             // LOOMORA_ERR_INTERNAL
    internal const int ErrTooLargeForPlatform = -22; // LOOMORA_ERR_TOO_LARGE_FOR_PLATFORM
    internal const int ProfileFull = 1;              // LOOMORA_PROFILE_FULL
    internal const int ProfileLight = 2;             // LOOMORA_PROFILE_LIGHT

    // int32_t (*loomora_sink_fn)(void *user, const uint8_t *data, size_t len): 0 to go on.
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate int SinkCallback(nint user, byte* data, nuint length);

    [LibraryImport(Library, EntryPoint = "loomora_project_open_path")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProjectOpenPath([MarshalAs(UnmanagedType.LPUTF8Str)] string path,
                                                nint progress, nint user, out nint project,
                                                out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_project_close")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void ProjectClose(nint project);

    [LibraryImport(Library, EntryPoint = "loomora_project_is_light")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProjectIsLight(nint project);

    [LibraryImport(Library, EntryPoint = "loomora_validate_memory")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ValidateMemory(byte* data, nuint length, nint progress, nint user,
                                               out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_project_export_stream")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial int ProjectExportStreamRaw(nint project, int profile, uint* resultIds,
                                                      nuint resultCount,
                                                      [MarshalAs(UnmanagedType.LPUTF8Str)] string modifiedAt,
                                                      uint options, nint sink, nint user,
                                                      out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_report_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ReportCount(nint report);

    [LibraryImport(Library, EntryPoint = "loomora_report_error_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ReportErrorCount(nint report);

    [LibraryImport(Library, EntryPoint = "loomora_report_free")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void ReportFree(nint report);

    // Every result of the project (no subset, no options) into `sink`, called once per chunk. The
    // delegate is kept alive until the native call returns.
    internal static int ProjectExportStream(nint project, int profile, string modifiedAt,
                                            SinkCallback sink, out nint report)
    {
        nint callback = Marshal.GetFunctionPointerForDelegate(sink);
        int rc = ProjectExportStreamRaw(project, profile, null, 0, modifiedAt, 0, callback, 0,
                                        out report);
        GC.KeepAlive(sink);
        return rc;
    }

    // ---- reader, export and editor of loomora_project.h (task T019): declarations only ----
    // Strings are UTF-8 (LPUTF8Str); handles are opaque nint; a pointer parameter that the C API
    // allows to be NULL is a raw pointer, null when absent. Variable-size results follow the C
    // convention: the length needed (or a negative LOOMORA_ERR_*), bytes written when cap suffices.

    internal const int ErrNotFound = -18;        // LOOMORA_ERR_NOT_FOUND
    internal const int ErrCancelled = -19;       // LOOMORA_ERR_CANCELLED
    internal const int ErrHasDependents = -20;   // LOOMORA_ERR_HAS_DEPENDENTS
    internal const int ErrInvalidItem = -21;     // LOOMORA_ERR_INVALID_ITEM
    internal const int ErrReadOnlyProject = -17; // LOOMORA_ERR_READ_ONLY_PROJECT
    internal const int ErrCorrupt = -12;         // LOOMORA_ERR_CORRUPT (also a damaged or foreign progress record)
    internal const int ErrAmbiguous = -23;       // LOOMORA_ERR_AMBIGUOUS (loomora_workshop_unweave, loomora_workshop.h)

    internal const int KindFrame = 1;  // LOOMORA_KIND_FRAME
    internal const int KindLayout = 2; // LOOMORA_KIND_LAYOUT
    internal const int KindImage = 3;  // LOOMORA_KIND_IMAGE
    internal const int KindSpool = 4;  // LOOMORA_KIND_SPOOL
    internal const int KindResult = 5; // LOOMORA_KIND_RESULT
    internal const int KindAnchored = 7; // LOOMORA_KIND_ANCHORED (ADR 0048)
    internal const int KindString = 6; // LOOMORA_KIND_STRING (spec 014): only in dependents and reports

    internal const int OpRemove = 1; // LOOMORA_OP_REMOVE
    internal const int OpChange = 2; // LOOMORA_OP_CHANGE

    internal const uint SaveStoreAll = 1; // LOOMORA_SAVE_STORE_ALL
    internal const uint MeshNormals = 1;  // LOOMORA_MESH_NORMALS
    internal const uint MeshUvs = 2;      // LOOMORA_MESH_UVS

    // loomora_nail: 88 bytes, 8-byte aligned (axis[3] is split into three floats to stay blittable).
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraNail
    {
        internal uint Id, Kind, Flags, Side;
        internal double X, Y, Z, Diameter, Length;
        internal float Axis0, Axis1, Axis2, FaceU, FaceV;
        internal uint FaceTriangle, Reserved0, Reserved1;
    }

    // loomora_step: 12 bytes.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraStep
    {
        internal uint Nail, SpoolIndex;
        internal byte Rotation, Type, Level, Reserved;
    }

    // loomora_mesh_info: 24 bytes.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraMeshInfo
    {
        internal ulong Vertices, Triangles;
        internal uint Flags, Reserved;
    }

    [LibraryImport(Library, EntryPoint = "loomora_project_open_memory")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProjectOpenMemory(byte* data, nuint length, nint progress, nint user,
                                                  out nint project, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_report_issue")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ReportIssue(nint report, nuint index, out int severity, out int itemKind,
                                            out uint itemId);

    [LibraryImport(Library, EntryPoint = "loomora_report_text")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ReportText(nint report, nuint index, int field, byte* buffer,
                                            nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_project_manifest")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectManifest(nint project, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_project_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectCount(nint project, int kind);

    [LibraryImport(Library, EntryPoint = "loomora_project_ids")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectIds(nint project, int kind, uint* ids, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_project_item_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectItemJson(nint project, int kind, uint id, byte* buffer,
                                                 nuint capacity);

    // The anchored sets of the project file as a JSON array: each {"id", "name", "image", "placement"} (null while a set has no rules).
    [LibraryImport(Library, EntryPoint = "loomora_project_anchored_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectAnchoredJson(nint project, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_project_entry_size")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectEntrySize(nint project,
                                                  [MarshalAs(UnmanagedType.LPUTF8Str)] string entry);

    [LibraryImport(Library, EntryPoint = "loomora_project_read_entry")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ProjectReadEntry(nint project,
                                                  [MarshalAs(UnmanagedType.LPUTF8Str)] string entry,
                                                  ulong offset, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_layout_nail_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long LayoutNailCount(nint project, uint layout);

    [LibraryImport(Library, EntryPoint = "loomora_layout_read_nails")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long LayoutReadNails(nint project, uint layout, ulong first, nuint count,
                                                 LoomoraNail* output);

    // The nails of a result (spec 014, contracts/c-api.md section 5): its stored nails for an anchored run, else its layout's.
    [LibraryImport(Library, EntryPoint = "loomora_result_nail_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ResultNailCount(nint project, uint result);

    [LibraryImport(Library, EntryPoint = "loomora_result_read_nails")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ResultReadNails(nint project, uint result, ulong first, nuint count,
                                                        LoomoraNail* output);

    [LibraryImport(Library, EntryPoint = "loomora_layout_nail_label")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long LayoutNailLabel(nint project, uint layout, uint nailId, byte* buffer,
                                                 nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_result_step_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ResultStepCount(nint project, uint result);

    [LibraryImport(Library, EntryPoint = "loomora_result_read_steps")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ResultReadSteps(nint project, uint result, ulong first, nuint count,
                                                 LoomoraStep* output);

    [LibraryImport(Library, EntryPoint = "loomora_frame_mesh_info")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int FrameMeshInfo(nint project, uint frame, LoomoraMeshInfo* info);

    [LibraryImport(Library, EntryPoint = "loomora_frame_read_vertices")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long FrameReadVertices(nint project, uint frame, ulong first, nuint count,
                                                   float* xyz);

    [LibraryImport(Library, EntryPoint = "loomora_frame_read_triangles")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long FrameReadTriangles(nint project, uint frame, ulong first, nuint count,
                                                    uint* abc);

    [LibraryImport(Library, EntryPoint = "loomora_frame_read_normals")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long FrameReadNormals(nint project, uint frame, ulong first, nuint count,
                                                  float* xyz);

    [LibraryImport(Library, EntryPoint = "loomora_frame_read_uvs")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long FrameReadUvs(nint project, uint frame, ulong first, nuint count, float* uv);

    [LibraryImport(Library, EntryPoint = "loomora_project_export_path")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProjectExportPath(nint project,
                                                  [MarshalAs(UnmanagedType.LPUTF8Str)] string path,
                                                  int profile, uint* resultIds, nuint resultCount,
                                                  [MarshalAs(UnmanagedType.LPUTF8Str)] string modifiedAt,
                                                  uint options, nint progress, nint user, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_editor_create")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorCreate(byte* projectIdRandom16,
                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string title,
                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string createdAt,
                                             out nint editor);

    [LibraryImport(Library, EntryPoint = "loomora_editor_open_path")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorOpenPath([MarshalAs(UnmanagedType.LPUTF8Str)] string path,
                                               nint progress, nint user, out nint editor, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_editor_close")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void EditorClose(nint editor);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_spool")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddSpool(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                               out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_frame")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddFrame(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                               out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_layout")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddLayout(nint editor, uint frame,
                                                [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                                LoomoraNail* nails, nuint count, out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_anchored")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddAnchored(nint editor, uint image, [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                                  out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_anchored_rename")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAnchoredRename(nint editor, uint set, [MarshalAs(UnmanagedType.LPUTF8Str)] string name);

    [LibraryImport(Library, EntryPoint = "loomora_editor_layout_set_label")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorLayoutSetLabel(nint editor, uint layout, uint nailId,
                                                     [MarshalAs(UnmanagedType.LPUTF8Str)] string? label);

    [LibraryImport(Library, EntryPoint = "loomora_editor_layout_set_offset")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorLayoutSetOffset(nint editor, uint layout, double xMm, double yMm);

    [LibraryImport(Library, EntryPoint = "loomora_editor_image_set_width_cm")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorImageSetWidthCm(nint editor, uint image, double widthCm);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_image")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddImage(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                               byte* source, nuint sourceLength, byte* targetPng,
                                               nuint targetLength, byte* thumbPng, nuint thumbLength,
                                               out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_add_result")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorAddResult(nint editor,
                                                [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                                LoomoraStep* steps, nuint stepCount, byte* thumbPng,
                                                nuint thumbLength,
                                                [MarshalAs(UnmanagedType.LPUTF8Str)] string? settingsJson,
                                                out uint id);

    [LibraryImport(Library, EntryPoint = "loomora_editor_set_title")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetTitle(nint editor,
                                               [MarshalAs(UnmanagedType.LPUTF8Str)] string title);

    [LibraryImport(Library, EntryPoint = "loomora_editor_save_path")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSavePath(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string path,
                                               [MarshalAs(UnmanagedType.LPUTF8Str)] string modifiedAt,
                                               uint options, nint progress, nint user, out nint report);

    // The archive of the editor's staged project, in order, into the sink (the editor is only read). The sink is a
    // SinkCallback pointer (see ProjectExportStream); the caller keeps the delegate alive until the call returns.
    [LibraryImport(Library, EntryPoint = "loomora_editor_save_stream")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    private static partial int EditorSaveStreamRaw(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string modifiedAt,
                                                   uint options, nint sink, nint user, out nint report);

    internal static int EditorSaveStream(nint editor, string modifiedAt, uint options, SinkCallback sink, out nint report)
    {
        nint callback = Marshal.GetFunctionPointerForDelegate(sink);
        int rc = EditorSaveStreamRaw(editor, modifiedAt, options, callback, 0, out report);
        GC.KeepAlive(sink);
        return rc;
    }

    [LibraryImport(Library, EntryPoint = "loomora_editor_frame_set_mesh")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorFrameSetMesh(nint editor, uint frame, LoomoraMeshInfo* info,
                                                   float* xyz, uint* abc, float* normals, float* uvs);

    [LibraryImport(Library, EntryPoint = "loomora_editor_frame_set_attached_source")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorFrameSetAttachedSource(nint editor, uint frame,
                                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string? name,
                                                             byte* data, nuint length);

    [LibraryImport(Library, EntryPoint = "loomora_editor_set_extension")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetExtension(nint editor,
                                                   [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
                                                   byte* data, nuint length);

    [LibraryImport(Library, EntryPoint = "loomora_editor_set_compute")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetCompute(nint editor, byte* data, nuint length);

    [LibraryImport(Library, EntryPoint = "loomora_editor_replace_item")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorReplaceItem(nint editor, int kind, uint id,
                                                  [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                                  int confirmDependents);

    [LibraryImport(Library, EntryPoint = "loomora_editor_replace_layout_nails")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorReplaceLayoutNails(nint editor, uint layout, LoomoraNail* nails,
                                                         nuint count, int confirmDependents);

    [LibraryImport(Library, EntryPoint = "loomora_editor_replace_frame_mesh")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorReplaceFrameMesh(nint editor, uint frame, LoomoraMeshInfo* info,
                                                       float* xyz, uint* abc, float* normals, float* uvs,
                                                       int confirmDependents);

    [LibraryImport(Library, EntryPoint = "loomora_editor_replace_image")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorReplaceImage(nint editor, uint image,
                                                   [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
                                                   byte* source, nuint sourceLength, byte* targetPng,
                                                   nuint targetLength, byte* thumbPng, nuint thumbLength,
                                                   int confirmDependents);

    [LibraryImport(Library, EntryPoint = "loomora_editor_replace_thumbnail")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorReplaceThumbnail(nint editor, int kind, uint id, byte* png,
                                                       nuint length);

    [LibraryImport(Library, EntryPoint = "loomora_editor_remove_item")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorRemoveItem(nint editor, int kind, uint id, int confirmDependents);

    [LibraryImport(Library, EntryPoint = "loomora_editor_remove_item_report")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorRemoveItemReport(nint editor, int kind, uint id, int confirmDependents,
                                                       out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_editor_dependents")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long EditorDependents(nint editor, int kind, uint id, int operation, uint* pairs,
                                                  nuint capPairs);

    [LibraryImport(Library, EntryPoint = "loomora_editor_set_order")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetOrder(nint editor, int kind, uint* ids, nuint count);

    // Replaces the bookmarks of a result by the steps of a JSON array ("[]" removes them all).
    [LibraryImport(Library, EntryPoint = "loomora_editor_set_result_bookmarks")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetResultBookmarks(nint editor, uint result,
                                                         [MarshalAs(UnmanagedType.LPUTF8Str)] string json);

    // The export settings as one JSON object ("{}" when none). Called with a null buffer and capacity 0, it returns the length.
    [LibraryImport(Library, EntryPoint = "loomora_editor_export_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long EditorExportJson(nint editor, byte* buffer, nuint capacity);

    // Replaces the whole export settings by the JSON object of `json`: a member it leaves out is removed.
    [LibraryImport(Library, EntryPoint = "loomora_editor_set_export")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int EditorSetExport(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string json);

    [LibraryImport(Library, EntryPoint = "loomora_editor_items_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long EditorItemsJson(nint editor, int kind, byte* buffer, nuint capacity);

    // "Bonjour " + input, computed by the backend; null when the backend reports an error.
    internal static string? Greet(string input)
    {
        byte[] utf8 = Encoding.UTF8.GetBytes(input);
        byte[] output = new byte[utf8.Length + 64]; // "Bonjour " + input
        fixed (byte* inputPointer = utf8.Length > 0 ? utf8 : new byte[1]) // never a null pointer
        fixed (byte* outputPointer = output)
        {
            int written = GreetRaw(inputPointer, (nuint)utf8.Length, outputPointer, (nuint)output.Length);
            return written < 0 ? null : Encoding.UTF8.GetString(output, 0, written);
        }
    }

    internal static string EolWarning() => Marshal.PtrToStringUTF8(EolWarningRaw()) ?? string.Empty;

    internal static string BuildCompiler() => Marshal.PtrToStringUTF8(BuildCompilerRaw()) ?? string.Empty;

    // The ProbeResult JSON line (ASCII, without a line end), or null if the backend cannot build it.
    internal static string? ProbeRecord(string platformId, string input, string displayedText,
                                        bool displayed, uint displayMs, long rssKb,
                                        bool eolWarningShown, string disabledFeatures,
                                        string timestampUtc)
    {
        // First call with no room measures, second one fills the buffer.
        nuint needed = ProbeRecordRaw(platformId, UiModern, CoreNative, input, displayedText,
                                      displayed ? 1 : 0, displayMs, rssKb, eolWarningShown ? 1 : 0,
                                      disabledFeatures, timestampUtc, null, 0);
        if (needed == 0)
            return null;
        byte[] line = new byte[(int)needed];
        fixed (byte* linePointer = line)
        {
            nuint written = ProbeRecordRaw(platformId, UiModern, CoreNative, input, displayedText,
                                           displayed ? 1 : 0, displayMs, rssKb,
                                           eolWarningShown ? 1 : 0, disabledFeatures, timestampUtc,
                                           linePointer, needed);
            return written == needed ? Encoding.UTF8.GetString(line) : null;
        }
    }

    // Shape (loomora_shape.h): the outline of a support as a closed polyline, its validation by field, and the
    // frame JSON of the editor. Every text is UTF-8 JSON; the results follow the usual buffer convention.
    [LibraryImport(Library, EntryPoint = "loomora_shape_resolve")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ShapeResolve([MarshalAs(UnmanagedType.LPUTF8Str)] string jsonParams,
                                             double* points, nuint capPoints, nuint* count);

    [LibraryImport(Library, EntryPoint = "loomora_shape_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ShapeValidate([MarshalAs(UnmanagedType.LPUTF8Str)] string jsonParams,
                                              out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_shape_frame_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ShapeFrameJson([MarshalAs(UnmanagedType.LPUTF8Str)] string jsonParams,
                                                byte* buffer, nuint capacity);

    // Image operations (spec 004, loomora_image.h): pixel maths on RGBA8 buffers (4 bytes per pixel, straight
    // alpha, row by row, top to bottom). Each returns the byte length of its result, or a negative error code;
    // with out null and cap 0 it only measures (and reports the size of the result).
    [LibraryImport(Library, EntryPoint = "loomora_image_adjust")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ImageAdjust(byte* rgba, int width, int height, double brightness,
                                             double contrast, double gamma, double blur, int threshold,
                                             uint flags, byte* output, nuint capacity, byte* scratch,
                                             nuint scratchCapacity);

    [LibraryImport(Library, EntryPoint = "loomora_image_crop_rotate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ImageCropRotate(byte* rgba, int width, int height, uint flags,
                                                 double rotation, int cropX, int cropY, int cropWidth,
                                                 int cropHeight, int* outputWidth, int* outputHeight,
                                                 byte* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_image_thumbnail")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long ImageThumbnail(byte* rgba, int width, int height, int maxSide,
                                                int* outputWidth, int* outputHeight, byte* output,
                                                nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_image_detect")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ImageDetect(byte* rgba, int width, int height, out int type, out int mode);

    // The compute parameters (compute.json, ADR 0025 and 0029): validates and normalises the text against the items of
    // the editor, which is only read. Returns the length of the normalised JSON, written to buffer when capacity is
    // enough (a call with a null buffer and capacity 0 measures it), or a negative code. report names the refused
    // field; free it with ReportFree.
    [LibraryImport(Library, EntryPoint = "loomora_jobs_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long JobsValidate([MarshalAs(UnmanagedType.LPUTF8Str)] string json, nint editor,
                                              byte* buffer, nuint capacity, out nint report);

    // The nail sources of the frames and images (loomora_project.h, spec 014, contracts/c-api.md section 3). Pure: the editor is
    // only read. The string results follow the buffer convention of JobsValidate.
    [LibraryImport(Library, EntryPoint = "loomora_jobs_nail_sources")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long JobsNailSources([MarshalAs(UnmanagedType.LPUTF8Str)] string json, nint editor,
                                                        byte* buffer, nuint capacity);

    // The default length and lines of a String (contracts/c-api.md section 7.1). Pure.
    [LibraryImport(Library, EntryPoint = "loomora_jobs_string_defaults")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long JobsStringDefaults([MarshalAs(UnmanagedType.LPUTF8Str)] string stringJson, nint editor,
                                                           byte* buffer, nuint capacity);

    // Sets the type of an image in the compute.json text and resets an anchored fill it forbids (contracts/c-api.md section 7.2).
    // The report holds the warnings (jobs.fill_reset). Free it with ProjectBackend.TakeReport. Pure.
    [LibraryImport(Library, EntryPoint = "loomora_jobs_set_image_type")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long JobsSetImageType([MarshalAs(UnmanagedType.LPUTF8Str)] string json, uint image,
                                                         [MarshalAs(UnmanagedType.LPUTF8Str)] string type, byte* buffer,
                                                         nuint capacity, out nint report);

    // The nail placement check (loomora_placement.h, spec 005): 0 when every rule of the parameters holds, otherwise
    // the code, with the JSON name of the refused member in field and the English reason in message (both NUL-terminated).
    [LibraryImport(Library, EntryPoint = "loomora_placement_check")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PlacementCheck(nint editor, [MarshalAs(UnmanagedType.LPUTF8Str)] string paramsJson,
                                               int hasImage, byte* field, nuint fieldCap, byte* message, nuint messageCap);

    // The whole check of a run's input (loomora_placement.h, spec 005): the rules of loomora_placement_check, then the
    // outline, the exclusions and the raster of the input, as loomora_placement_run refuses them. It enables the run
    // that computes the nails. 0 when every rule holds, otherwise the code, with the JSON name of the refused member in field and the English
    // reason in message (both NUL-terminated).
    [LibraryImport(Library, EntryPoint = "loomora_placement_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PlacementValidate(nint editor, LoomoraPlacementInput* input, byte* field, nuint fieldCap,
                                                  byte* message, nuint messageCap);

    // The containment of a layout of `frame` on its support, shifted by the offset stored with the layout
    // (loomora_composition.h, spec 007): 0 when every nail lies inside the support, otherwise the code, with the refused
    // member in field and the English reason in message (both NUL-terminated). Does not change the editor.
    [LibraryImport(Library, EntryPoint = "loomora_composition_fit_check")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int CompositionFitCheck(nint editor, uint frame, uint layout,
                                                    byte* field, nuint fieldCap, byte* message, nuint messageCap);

    // loomora_point (loomora_placement.h): millimetres, frame convention.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraPoint
    {
        internal double X, Y;
    }

    // loomora_solid_ring (loomora_placement.h): a ring of loomora_placement_solid_shapes, as the index of its first point, its point count
    // and its kind (LOOMORA_RING_OUTER 1 or LOOMORA_RING_HOLE 2).
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraSolidRing
    {
        internal nuint First, Count;
        internal int Kind;
    }

    // loomora_placement_input (loomora_placement.h): the caller keeps every array alive during the call.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraPlacementInput
    {
        internal byte* ParamsJson;
        internal double WidthMm, HeightMm;
        internal LoomoraPoint* Outline;
        internal nuint OutlineCount;
        internal LoomoraPoint* Exclusions;
        internal nuint* ExclusionCounts;
        internal nuint ExclusionTotal;
        internal byte* Gray;
        internal uint GrayWidth, GrayHeight;
    }

    // Runs the placement (contracts/c-api-placement.md, Run). Blocking: call it on a worker thread. On success the handle
    // is returned in handle and must be freed with PlacementFree; on a refusal field names the refused member.
    [LibraryImport(Library, EntryPoint = "loomora_placement_run")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PlacementRun(nint editor, LoomoraPlacementInput* input, nint progress, nint user,
                                             out nint handle, byte* field, nuint fieldCap);

    // The placed nails and the report of a run: the count, then the records, then the JSON report (a NULL buffer
    // with capacity 0 measures the report).
    [LibraryImport(Library, EntryPoint = "loomora_placement_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PlacementCount(nint placement);

    [LibraryImport(Library, EntryPoint = "loomora_placement_read")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PlacementRead(nint placement, LoomoraNail* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_placement_report")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PlacementReport(nint placement, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_placement_free")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void PlacementFree(nint placement);

    // loomora_placement_solid_shapes (loomora_placement.h): the outer rings and the holes of the solid shapes of a gray raster, in mm from
    // the centre of the box. A call with NULL buffers and capacity 0 measures them (LOOMORA_ERR_CAPACITY sets the counts), then a call
    // with buffers of those sizes fills them. Traces the whole raster on each call.
    [LibraryImport(Library, EntryPoint = "loomora_placement_solid_shapes")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PlacementSolidShapes(byte* gray, uint grayWidth, uint grayHeight, nuint grayLen, double widthMm,
                                                     double heightMm, LoomoraPoint* points, nuint capPoints, LoomoraSolidRing* rings,
                                                     nuint capRings, nuint* pointCount, nuint* ringCount);

    // loomora_placement_default_threshold (loomora_placement.h, spec 008): the automatic black and white threshold of an image
    // as RGBA, row 0 at the top, from 0 to 255.
    [LibraryImport(Library, EntryPoint = "loomora_placement_default_threshold")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial uint PlacementDefaultThreshold(byte* rgba, int width, int height);

    // loomora_fill_check (loomora_placement.h, spec 011, Q10): 1 when the fill is allowed on the image type, 0 when it
    // is refused (reason holds the NUL-terminated text, truncated to reasonSize), -1 for a NULL argument or an unknown name.
    [LibraryImport(Library, EntryPoint = "loomora_fill_check")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int FillCheck([MarshalAs(UnmanagedType.LPUTF8Str)] string imageType,
                                          [MarshalAs(UnmanagedType.LPUTF8Str)] string fill, byte* reason, nuint reasonSize);

    // ---- Nail table import and validation (loomora_nails.h, spec 004) ---------------------------
    internal const int NailsCsv = 1;
    internal const int NailsTsv = 2;
    internal const int NailsJson = 3;
    internal const int NailsSvg = 4;
    internal const int NailsDxf = 5;

    // Returns 0 (list holds the nails), LOOMORA_ERR_INVALID_ITEM (report lists the errors with their line
    // numbers, no nail is returned) or another negative code. Free the list with NailListFree, the report
    // with ReportFree.
    [LibraryImport(Library, EntryPoint = "loomora_nails_import")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int NailsImport(int format, byte* data, nuint length,
                                            [MarshalAs(UnmanagedType.LPUTF8Str)] string? frameJson,
                                            out nint list, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_nails_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int NailsValidate(LoomoraNail* nails, nuint count,
                                              [MarshalAs(UnmanagedType.LPUTF8Str)] string? frameJson,
                                              double minDistance, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_nails_check_limits")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int NailsCheckLimits(LoomoraNail* nails, nuint count,
                                                 [MarshalAs(UnmanagedType.LPUTF8Str)] string? nailingAreaJson,
                                                 uint maxNails, out nint report);

    [LibraryImport(Library, EntryPoint = "loomora_nail_list_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long NailListCount(nint list);

    [LibraryImport(Library, EntryPoint = "loomora_nail_list_read")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long NailListRead(nint list, ulong first, nuint count, LoomoraNail* output);

    [LibraryImport(Library, EntryPoint = "loomora_nail_list_label")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long NailListLabel(nint list, ulong index, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_nail_list_free")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void NailListFree(nint list);

    // ---- workshop, progress and exports (loomora_workshop.h, loomora_export.h, loomora_nails_export of
    // loomora_nails.h, spec 004): declarations only. Handles are opaque nint; the sink and progress
    // callbacks are native function pointers (nint), as in the project block above.

    // loomora_workshop_step: 40 bytes.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraWorkshopStep
    {
        internal ulong Step, Steps;
        internal uint Nail, NextNail, SpoolIndex;
        internal byte Rotation;
        internal nuint LineLen;
    }

    // loomora_progress: step, bookmark count, 256 bookmarks, then updated_at (40 bytes, NUL-terminated).
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraProgress
    {
        internal ulong Step;
        internal uint BookmarkCount;
        internal fixed ulong Bookmarks[256];
        internal fixed byte UpdatedAt[40];
    }

    // loomora_pdf_template_options: 48 bytes. All lengths are millimetres.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraPdfTemplateOptions
    {
        internal double WidthMm, HeightMm, ScalePercent;
        internal int Page;
        internal double OverlapMm;
        internal double MarginMm;
    }

    // loomora_nail_template_input: 40 bytes on a 64-bit build. The caller keeps every array and string alive for the call.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraNailTemplateInput
    {
        internal LoomoraNail* Nails;
        internal byte** Labels;
        internal nuint NailCount;
        internal byte* ShapeJson;
        internal byte* NailingAreaName;
    }

    [LibraryImport(Library, EntryPoint = "loomora_workshop_open")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int WorkshopOpen(nint project, uint result, out nint workshop);

    [LibraryImport(Library, EntryPoint = "loomora_workshop_close")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void WorkshopClose(nint workshop);

    [LibraryImport(Library, EntryPoint = "loomora_workshop_describe")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int WorkshopDescribe(nint workshop, ulong step, int convention,
                                                 LoomoraWorkshopStep* output, byte* line, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_workshop_unweave")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int WorkshopUnweave(nint workshop, ulong currentStep, uint* nails, nuint count,
                                                ulong* found);

    [LibraryImport(Library, EntryPoint = "loomora_progress_save")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProgressSave([MarshalAs(UnmanagedType.LPUTF8Str)] string dir,
                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string projectId,
                                             uint resultId, LoomoraProgress* state,
                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string updatedAt);

    [LibraryImport(Library, EntryPoint = "loomora_progress_load")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ProgressLoad([MarshalAs(UnmanagedType.LPUTF8Str)] string dir,
                                             [MarshalAs(UnmanagedType.LPUTF8Str)] string projectId,
                                             uint resultId, LoomoraProgress* state);

    [LibraryImport(Library, EntryPoint = "loomora_export_pdf_template")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ExportPdfTemplate(LoomoraPdfTemplateOptions* options, LoomoraNail* nails,
                                                  nuint count, nint sink, nint user, nint progress);

    [LibraryImport(Library, EntryPoint = "loomora_export_nail_template")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ExportNailTemplate(LoomoraPdfTemplateOptions* options,
                                                   LoomoraNailTemplateInput* input, nint sink, nint user,
                                                   nint progress);

    // Formats of loomora_export.h: the manual instructions (loomora_export_instructions) and the machine files
    // (loomora_export_machine).
    internal const int InstructionsTextList = 1; // LOOMORA_INSTRUCTIONS_TEXT_LIST
    internal const int InstructionsCsvList = 2;  // LOOMORA_INSTRUCTIONS_CSV_LIST
    internal const int InstructionsSheet = 3;    // LOOMORA_INSTRUCTIONS_SHEET
    internal const int MachineGCode = 1;         // LOOMORA_MACHINE_GCODE
    internal const int MachineSvg = 2;           // LOOMORA_MACHINE_SVG
    internal const int MachineJson = 3;          // LOOMORA_MACHINE_JSON
    internal const int MachineCsv = 4;           // LOOMORA_MACHINE_CSV

    [LibraryImport(Library, EntryPoint = "loomora_export_instructions")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ExportInstructions(nint project, uint result, int format,
                                                   [MarshalAs(UnmanagedType.LPUTF8Str)] string optionsJson,
                                                   nint sink, nint user, nint progress);

    [LibraryImport(Library, EntryPoint = "loomora_export_machine")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int ExportMachine(nint project, uint result, int format,
                                              [MarshalAs(UnmanagedType.LPUTF8Str)] string optionsJson,
                                              nint sink, nint user, nint progress);

    // labels: NULL, or one NUL-terminated UTF-8 pointer per nail (the caller builds the array).
    [LibraryImport(Library, EntryPoint = "loomora_nails_export")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long NailsExport(int format, LoomoraNail* nails, byte** labels, nuint count,
                                             double feedMmMin, byte* buffer, nuint capacity);

    // ---- path computation, US1 subset (loomora_path.h, spec 006, task T056): declarations only -------------
    // Handles (loomora_path_job, loomora_project) are opaque nint. The progress callback is the
    // loomora_progress_fn of loomora_project.h, passed as a native function pointer (nint) from a ProgressCallback
    // delegate that the caller keeps alive until the call returns, as for the sink above. Variable-size results
    // are read into caller buffers (buffer and capacity), with the return value as the C header states.

    // int32_t (*loomora_progress_fn)(void *user, uint64_t done, uint64_t total) of loomora_project.h.
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate int ProgressCallback(nint user, ulong done, ulong total);

    // loomora_path_progress: 48 bytes (phase, stop_reason, lines, length_mm, error_percent, level, canvas_w,
    // canvas_h, reserved), field order and types of the C struct. The size is checked at compile time below.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraPathProgress
    {
        internal uint Phase, StopReason;
        internal ulong Lines;
        internal double LengthMm, ErrorPercent;
        internal uint Level, CanvasW, CanvasH, Reserved;
    }

    // Run-time check of the 48-byte layout (sizeof of a user struct is not a C# constant, so it cannot be a const):
    // PathComputationSession refuses to start when it differs.
    internal static readonly int PathProgressSize = sizeof(LoomoraPathProgress);

    // loomora_path_segment: 32 bytes, four doubles. One string: its start (ax, ay) and its end (bx, by), in mm from the centre
    // of the frame, y up.
    [StructLayout(LayoutKind.Sequential)]
    internal struct LoomoraPathSegment
    {
        internal double Ax, Ay, Bx, By;
    }

    // Run-time check of the 32-byte layout, as PathProgressSize: PathComputationSession refuses to start when it differs.
    internal static readonly int PathSegmentSize = sizeof(LoomoraPathSegment);

    [LibraryImport(Library, EntryPoint = "loomora_path_api_version")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial uint PathApiVersion();

    [LibraryImport(Library, EntryPoint = "loomora_path_job_create")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PathJobCreate(nint project, [MarshalAs(UnmanagedType.LPUTF8Str)] string requestJson,
                                              byte* targetRgba, uint targetWidth, uint targetHeight,
                                              ulong availableBytes, out nint job);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_free")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial void PathJobFree(nint job);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_advance")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PathJobAdvance(nint job, uint maxLines, nint progress, nint user);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_progress")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PathJobProgress(nint job, LoomoraPathProgress* output);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_step_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobStepCount(nint job);

    // The nails of the job (spec 014, contracts/c-api.md section 2): the layout nails, or the anchored nails placed once the
    // placement step has ended. Negative when the job is null.
    [LibraryImport(Library, EntryPoint = "loomora_path_job_nail_count")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobNailCount(nint job);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_read_steps")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobReadSteps(nint job, ulong first, nuint count, LoomoraStep* output);

    // The strings of the job in step order. A null output gives their count.
    [LibraryImport(Library, EntryPoint = "loomora_path_job_segments")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobSegments(nint job, LoomoraPathSegment* output, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_preview")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobPreview(nint job, uint maxSide, byte* rgba, nuint capacity,
                                                uint* width, uint* height);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_thumbnail_png")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobThumbnailPng(nint job, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_canvas_png")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobCanvasPng(nint job, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_settings")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobSettings(nint job, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_result_json")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobResultJson(nint job, [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
                                                   [MarshalAs(UnmanagedType.LPUTF8Str)] string createdAt,
                                                   byte* buffer, nuint capacity, byte* message, nuint messageCapacity);

    // Estimate and validation (contracts/c-api-path.md, task T063). loomora_path_validate returns 0 when the request
    // is valid, LOOMORA_ERR_INVALID_ITEM with "<field>: <message>" in message (capacity bytes, NUL-terminated), or
    // LOOMORA_ERR_NO_MEMORY when the lowest level does not fit availableBytes. loomora_path_canvas_bytes returns the
    // bytes needed at one level (0 standard, 1 high_quality, 2 low_memory), or a negative code.
    [LibraryImport(Library, EntryPoint = "loomora_path_validate")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial int PathValidate(nint project, [MarshalAs(UnmanagedType.LPUTF8Str)] string requestJson,
                                             ulong availableBytes, byte* message, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_canvas_bytes")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathCanvasBytes(nint project, [MarshalAs(UnmanagedType.LPUTF8Str)] string requestJson,
                                                 int level);

    // GPU engine (spec 009, contracts/c-api-path-gpu.md): functions of API version 2 only. A version 1 library has no
    // entry point for them, so the caller checks PathApiVersion() first (PathComputationSession.HasGpuFunctions). Both
    // write a JSON object into the buffer and return its byte length without the NUL. A null buffer gives the length.
    [LibraryImport(Library, EntryPoint = "loomora_path_gpu_info")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathGpuInfo(int refresh, byte* buffer, nuint capacity);

    [LibraryImport(Library, EntryPoint = "loomora_path_job_engine")]
    [DefaultDllImportSearchPaths(DllImportSearchPath.AssemblyDirectory)]
    internal static partial long PathJobEngine(nint job, byte* buffer, nuint capacity);

    // Available physical memory (Services/Memory.cs, spec 006 T074, FR-013). GlobalMemoryStatusEx of kernel32 returns
    // nonzero on success; dwLength must hold the size of MemoryStatusEx before the call.
    [LibraryImport("kernel32.dll", EntryPoint = "GlobalMemoryStatusEx")]
    internal static partial int GlobalMemoryStatusEx(ref MemoryStatusEx status);
}

// MEMORYSTATUSEX of winbase.h: the layout of the Windows structure (sequential, 64 bytes on every target).
[StructLayout(LayoutKind.Sequential)]
internal struct MemoryStatusEx
{
    public uint dwLength;
    public uint dwMemoryLoad;
    public ulong ullTotalPhys;
    public ulong ullAvailPhys;
    public ulong ullTotalPageFile;
    public ulong ullAvailPageFile;
    public ulong ullTotalVirtual;
    public ulong ullAvailVirtual;
    public ulong ullAvailExtendedVirtual;
}
