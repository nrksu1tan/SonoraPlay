#pragma once

//
// When the mini player is shown: by the button (until the main window is back), or by itself while a sender is
// connected, depending on the setting. Pure logic, see MainDlg::UpdateMiniPlayer.
//
namespace MiniPlayerPolicy
{
    // (the values of the setting "MiniPlayerMode")
    enum class Mode
    {
        WhenMinimized,      // the main window is minimized or hidden in the tray
        Always,             // while a sender is connected
        Manually            // only with the button "Mini player"
    };

    struct State
    {
        bool    enabled{ true };        // the setting "Mini player"
        Mode    mode{ Mode::WhenMinimized };
        bool    requested{ false };     // the button "Mini player" (or the tray menu) has been used
        bool    dismissed{ false };     // "Hide the mini player" (until the main window is back or a new sender)
        bool    session{ false };       // a sender is connected
        bool    mainHidden{ false };    // the main window is minimized or hidden in the tray
    };

    inline bool ShouldShow(const State& state) noexcept
    {
        if (!state.enabled)
        {
            return false;
        }
        if (state.requested)
        {
            return true;
        }
        if (!state.session || state.dismissed)
        {
            return false;
        }
        switch (state.mode)
        {
        case Mode::Always:
            return true;

        case Mode::WhenMinimized:
            return state.mainHidden;

        default:
            return false;
        }
    }
}
