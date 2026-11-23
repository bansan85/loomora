// The live-region events of the main window, as a screen reader receives them: the runner is a UI
// Automation client that listens to LiveRegionChanged for the whole window (a subtree handler on the
// window element) and keeps the automation id of each element that raised one. The steps
// `expect_announced` of contracts/ui-test-mode.md read this list.
//
// The handler runs on a thread of the UI Automation client, never the UI thread; the list is
// guarded by a lock. The list is emptied by each action step (go, set, invoke, drop, launch), so
// `expect_announced` sees the events that the last action raised, not older ones.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading.Tasks;

namespace Loomora.WinUI.UiTest;

internal static partial class UiaClient
{
    private const int LiveRegionChangedEventId = 20024;
    private const int TreeScopeSubtree = 7;
    private const int NamePropertyId = 30005;

    private static readonly object LiveGate = new object();
    private static readonly List<string> LiveIds = new List<string>();
    private static LiveHandler? _handler;

    // Starts listening (once per process). Fails with the reason when the client API refuses.
    internal static Task StartLiveEventsAsync() =>
        RunAsync(() =>
        {
            if (_handler != null)
                return true;
            if (WindowHandle == IntPtr.Zero)
                throw new PeerException("no window for the UI Automation client");
            IUIAutomation automation = Automation;
            IUIAutomationElement window = automation.ElementFromHandle(WindowHandle);
            var handler = new LiveHandler();
            automation.AddAutomationEventHandler(LiveRegionChangedEventId, window, TreeScopeSubtree, IntPtr.Zero,
                                                 handler);
            _handler = handler;
            return true;
        });

    internal static bool LiveEventsStarted => _handler != null;

    // Forgets the events received so far.
    internal static void ClearLiveEvents()
    {
        lock (LiveGate)
            LiveIds.Clear();
    }

    // How many live-region events the element with this automation id raised since the last clear.
    internal static int LiveEventCount(string automationId)
    {
        lock (LiveGate)
            return LiveIds.FindAll(id => id == automationId).Count;
    }

    // The ids of the events received since the last clear, for a failure message.
    internal static string LiveEventSummary()
    {
        lock (LiveGate)
            return LiveIds.Count == 0 ? "none" : string.Join(", ", LiveIds);
    }

    private sealed class LiveHandler : IUIAutomationEventHandler
    {
        public void HandleAutomationEvent(IUIAutomationElement sender, int eventId)
        {
            string id;
            try
            {
                id = sender.GetCurrentPropertyValue(AutomationIdPropertyId) as string ?? string.Empty;
                if (id.Length == 0)
                    id = "(no id, name " + (sender.GetCurrentPropertyValue(NamePropertyId) as string) + ")";
            }
            catch (COMException)
            {
                id = "(unreadable)";
            }
            lock (LiveGate)
                LiveIds.Add(id);
        }
    }
}
