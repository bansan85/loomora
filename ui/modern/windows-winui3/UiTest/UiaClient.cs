// The Value pattern of a text box, through the Windows UI Automation client API.
//
// In this runtime the managed peer of a TextBox (TextBoxAutomationPeer) answers null to
// GetPattern(Value) and GetPattern(Text), and is not an IValueProvider, although the same control
// exposes the Value and Text patterns to any UI Automation client (checked with a client outside the
// process: ValuePattern and TextPattern listed for the Edit element). The framework supplies those
// patterns itself, behind the system provider, not through the managed peer. A screen reader reads
// and types the same way, so the runner does the same: it asks the system UI Automation client for
// the element of the window with the automation id and uses its ValuePattern. The control's Text
// property is never used (contracts/ui-test-mode.md, Rules).
//
// The client calls run on a thread pool thread (never the UI thread, whose provider answers the
// calls), so every member is asynchronous.
using System;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.UiTest;

internal static partial class UiaClient
{
    private const int TreeScopeDescendants = 4;
    private const int AutomationIdPropertyId = 30011;
    private const int ValuePatternId = 10002;
    private const int CallTimeoutMs = 10000;
    // The lookup retries until this deadline; it must stay below CallTimeoutMs.
    private const int LookupTimeoutMs = 2500;

    // The top-level window of the application under test (set by the runner).
    internal static IntPtr WindowHandle { get; set; }

    private static readonly object Gate = new object();
    private static IUIAutomation? _automation;

    private static IUIAutomation Automation
    {
        get
        {
            lock (Gate)
            {
                if (_automation == null)
                {
                    Type type = Type.GetTypeFromCLSID(new Guid("ff48dba4-60ef-4201-aa87-54103eef594e"))
                                ?? throw new PeerException("no UI Automation client");
                    _automation = (IUIAutomation)Activator.CreateInstance(type)!;
                }
                return _automation;
            }
        }
    }

    private static IUIAutomationValuePattern ValuePatternOf(string automationId)
    {
        if (WindowHandle == IntPtr.Zero)
            throw new PeerException("no window for the UI Automation client");
        IUIAutomation automation = Automation;
        IUIAutomationElement window = automation.ElementFromHandle(WindowHandle);
        IUIAutomationCondition condition =
            automation.CreatePropertyCondition(AutomationIdPropertyId, automationId);
        DateTime deadline = DateTime.UtcNow.AddMilliseconds(LookupTimeoutMs);
        IUIAutomationElement? element = window.FindFirst(TreeScopeDescendants, condition);
        while (element == null && DateTime.UtcNow < deadline)
        {
            Thread.Sleep(50);
            element = window.FindFirst(TreeScopeDescendants, condition);
        }
        if (element == null)
            throw new PeerException("the UI Automation client does not see the control");
        return (IUIAutomationValuePattern?)element.GetCurrentPattern(ValuePatternId)
               ?? throw new PeerException("the control has no value peer");
    }

    private static async Task<T> RunAsync<T>(Func<T> call)
    {
        Task<T> task = Task.Run(call);
        if (await Task.WhenAny(task, Task.Delay(CallTimeoutMs)) != task)
            throw new PeerException("the UI Automation client call did not answer in " + CallTimeoutMs + " ms");
        try
        {
            return await task;
        }
        catch (COMException e)
        {
            throw new PeerException("UI Automation refused: " + e.Message.Trim());
        }
    }

    internal static Task<string> ReadAsync(string automationId) =>
        RunAsync(() => ValuePatternOf(automationId).GetCurrentValue());

    internal static Task<bool> IsReadOnlyAsync(string automationId) =>
        RunAsync(() => ValuePatternOf(automationId).GetCurrentIsReadOnly() != 0);

    internal static Task SetAsync(string automationId, string value) =>
        RunAsync(() =>
        {
            IUIAutomationValuePattern pattern = ValuePatternOf(automationId);
            if (pattern.GetCurrentIsReadOnly() != 0)
                throw new PeerException("the value is read-only");
            pattern.SetValue(value);
            return true;
        });

    // ---- the part of the UI Automation client interfaces that is used (vtable order of
    // UIAutomationClient.h; the members that are not called are placeholders that keep the order) ----

    [ComImport, Guid("30cbe57d-d9d0-452a-ab13-7ac5ac4825ee"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IUIAutomation
    {
        void CompareElements();
        void CompareRuntimeIds();
        void GetRootElement();
        IUIAutomationElement ElementFromHandle(IntPtr window);
        void ElementFromPoint();
        void GetFocusedElement();
        void GetRootElementBuildCache();
        void ElementFromHandleBuildCache();
        void ElementFromPointBuildCache();
        void GetFocusedElementBuildCache();
        void CreateTreeWalker();
        void GetControlViewWalker();
        void GetContentViewWalker();
        void GetRawViewWalker();
        void GetRawViewCondition();
        void GetControlViewCondition();
        void GetContentViewCondition();
        void CreateCacheRequest();
        void CreateTrueCondition();
        void CreateFalseCondition();
        IUIAutomationCondition CreatePropertyCondition(int propertyId, [MarshalAs(UnmanagedType.Struct)] object value);
        void CreatePropertyConditionEx();
        void CreateAndCondition();
        void CreateAndConditionFromArray();
        void CreateAndConditionFromNativeArray();
        void CreateOrCondition();
        void CreateOrConditionFromArray();
        void CreateOrConditionFromNativeArray();
        void CreateNotCondition();
        void AddAutomationEventHandler(int eventId, IUIAutomationElement element, int scope, IntPtr cacheRequest,
                                       IUIAutomationEventHandler handler);
        void RemoveAutomationEventHandler(int eventId, IUIAutomationElement element,
                                          IUIAutomationEventHandler handler);
    }

    [ComImport, Guid("146c3c17-f12e-4e22-8c27-f894b9b79c69"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IUIAutomationEventHandler
    {
        void HandleAutomationEvent(IUIAutomationElement sender, int eventId);
    }

    [ComImport, Guid("352ffba8-0973-437c-a61f-f64cafd81df9"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IUIAutomationCondition
    {
    }

    [ComImport, Guid("d22108aa-8ac5-49a5-837b-37bbb3d7591e"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IUIAutomationElement
    {
        void SetFocus();
        void GetRuntimeId();
        IUIAutomationElement FindFirst(int scope, IUIAutomationCondition condition);
        void FindAll();
        void FindFirstBuildCache();
        void FindAllBuildCache();
        void BuildUpdatedCache();
        [return: MarshalAs(UnmanagedType.Struct)]
        object GetCurrentPropertyValue(int propertyId);
        void GetCurrentPropertyValueEx();
        void GetCachedPropertyValue();
        void GetCachedPropertyValueEx();
        void GetCurrentPatternAs();
        void GetCachedPatternAs();
        [return: MarshalAs(UnmanagedType.IUnknown)]
        object GetCurrentPattern(int patternId);
    }

    [ComImport, Guid("a94cd8b1-0844-4cd6-9d2d-640537ab39e9"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IUIAutomationValuePattern
    {
        void SetValue([MarshalAs(UnmanagedType.BStr)] string value);
        [return: MarshalAs(UnmanagedType.BStr)]
        string GetCurrentValue();
        int GetCurrentIsReadOnly();
    }
}
