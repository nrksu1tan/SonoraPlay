#include <gtest/gtest.h>

#include "MiniPlayerPolicy.h"

using MiniPlayerPolicy::Mode;
using MiniPlayerPolicy::ShouldShow;
using MiniPlayerPolicy::State;

namespace
{
    State Playing(Mode mode, bool mainHidden)
    {
        State state;
        state.mode = mode;
        state.session = true;
        state.mainHidden = mainHidden;
        return state;
    }
}

TEST(MiniPlayerPolicy, HiddenWhenSwitchedOff)
{
    State state = Playing(Mode::Always, true);
    state.enabled = false;
    state.requested = true;
    EXPECT_FALSE(ShouldShow(state));
}

TEST(MiniPlayerPolicy, TheButtonShowsItWithoutSender)
{
    State state;
    state.requested = true;

    for (const Mode mode : { Mode::WhenMinimized, Mode::Always, Mode::Manually })
    {
        state.mode = mode;
        EXPECT_TRUE(ShouldShow(state));
    }
}

TEST(MiniPlayerPolicy, TheButtonWinsOverDismissed)
{
    State state = Playing(Mode::Manually, true);
    state.requested = true;
    state.dismissed = true;
    EXPECT_TRUE(ShouldShow(state));
}

TEST(MiniPlayerPolicy, WhenMinimized)
{
    EXPECT_TRUE(ShouldShow(Playing(Mode::WhenMinimized, true)));
    EXPECT_FALSE(ShouldShow(Playing(Mode::WhenMinimized, false)));
}

TEST(MiniPlayerPolicy, Always)
{
    EXPECT_TRUE(ShouldShow(Playing(Mode::Always, true)));
    EXPECT_TRUE(ShouldShow(Playing(Mode::Always, false)));
}

TEST(MiniPlayerPolicy, ManuallyNeverByItself)
{
    EXPECT_FALSE(ShouldShow(Playing(Mode::Manually, true)));
    EXPECT_FALSE(ShouldShow(Playing(Mode::Manually, false)));
}

TEST(MiniPlayerPolicy, NothingByItselfWithoutSender)
{
    for (const Mode mode : { Mode::WhenMinimized, Mode::Always, Mode::Manually })
    {
        State state = Playing(mode, true);
        state.session = false;
        EXPECT_FALSE(ShouldShow(state));
    }
}

TEST(MiniPlayerPolicy, DismissedStaysHidden)
{
    for (const Mode mode : { Mode::WhenMinimized, Mode::Always })
    {
        State state = Playing(mode, true);
        state.dismissed = true;
        EXPECT_FALSE(ShouldShow(state));
    }
}

TEST(MiniPlayerPolicy, UnknownModeShowsNothingByItself)
{
    State state = Playing(static_cast<Mode>(7), true);
    EXPECT_FALSE(ShouldShow(state));
}
