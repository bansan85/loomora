// Unweaving (§10.3): finds the step of the current nail from the nails the user undid, among the last 20 steps.
// Pure logic, without UI: the wizard in WorkshopDialogs drives it. Nails are asked last touched first.
using System;
using System.Collections.Generic;
using System.Linq;

namespace Loomora.WinUI.Prototype;

internal enum UnweaveStage
{
    // Interleaved results only: the spool of the last nail.
    Spool,

    // One nail per answer, up to three: the last nail touched, then the nails touched before it.
    Nail,

    // Still ambiguous after three nails: the winding direction of the last move.
    Direction,

    // Position found, or still ambiguous and the safe resume step chosen.
    Done,
}

internal sealed class UnweaveSession
{
    public const int WindowSteps = 20;

    // The sample says that this spool colour was crossed on top within the last 20 steps of an interleaved result.
    public const string CrossedOnTopColour = "White";

    private readonly int _current;
    private readonly List<int> _nails = new List<int>();
    private List<int> _candidates = new List<int>();

    public UnweaveSession(int currentStep, bool interleaved)
    {
        _current = currentStep;
        for (int step = Math.Max(1, currentStep - WindowSteps + 1); step <= currentStep; step++)
            _candidates.Add(step);
        Stage = interleaved ? UnweaveStage.Spool : UnweaveStage.Nail;
    }

    public int CurrentStep => _current;

    public UnweaveStage Stage { get; private set; }

    // Set by the spool answer: a warning shown from then on, or null.
    public string? Warning { get; private set; }

    // The steps of the last 20 that still match every nail answered (the window at start).
    public IReadOnlyList<int> Candidates => _candidates;

    // The nails answered so far, last touched first.
    public int NailsEntered => _nails.Count;

    public bool Found => Stage == UnweaveStage.Done && _candidates.Count == 1;

    // The step to resume at: the found step, or the earliest step still possible. Going back never skips a nail.
    public int SafeResume => _candidates.Min();

    // k in "N - k": the number of steps back from the current step to the safe resume.
    public int BackSteps => _current - SafeResume;

    public void ChooseSpool(string colour)
    {
        Warning = colour == CrossedOnTopColour ? "Another spool was crossed on top." : null;
        Stage = UnweaveStage.Nail;
    }

    // Returns an error message when the nail does not fit the window (the stage stays), null when it is accepted.
    public string? AnswerNail(int nail)
    {
        if (Stage != UnweaveStage.Nail)
            throw new InvalidOperationException("No nail is asked at this stage.");
        if (nail < 1 || nail > WorkshopSample.NailCount)
            return "Enter a nail number from 1 to " + WorkshopSample.NailCount + ".";

        // The n-th nail answered is at offset n-1 before the step being searched.
        int offset = _nails.Count;
        List<int> matches = _candidates
            .Where(step => step - offset >= 1 && WorkshopSample.NailAt(step - offset) == nail)
            .ToList();
        if (matches.Count == 0)
            return "No step of the last 20 has this nail there. Check the number.";

        _nails.Add(nail);
        _candidates = matches;
        if (matches.Count == 1)
            Stage = UnweaveStage.Done;
        else if (_nails.Count == 3)
            Stage = UnweaveStage.Direction;
        return null;
    }

    // Returns an error message when no remaining step winds that way (the stage stays), null when accepted.
    public string? AnswerDirection(bool clockwise)
    {
        if (Stage != UnweaveStage.Direction)
            throw new InvalidOperationException("No direction is asked at this stage.");

        List<int> matches = _candidates.Where(step => IsClockwise(step) == clockwise).ToList();
        if (matches.Count == 0)
            return "No step of the last 20 winds that way. Check the direction.";

        _candidates = matches;
        Stage = UnweaveStage.Done;
        return null;
    }

    // Direction of the move from the previous nail to the step. Nails are numbered counter-clockwise on screen,
    // so a move to a higher nail (within half a turn) is counter-clockwise. A half turn exactly counts as counter-clockwise.
    private static bool IsClockwise(int step)
    {
        int count = WorkshopSample.NailCount;
        int delta = ((WorkshopSample.NailAt(step) - WorkshopSample.NailAt(step - 1)) % count + count) % count;
        return delta > count / 2;
    }
}
