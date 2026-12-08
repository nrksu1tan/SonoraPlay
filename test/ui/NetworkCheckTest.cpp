#include <gtest/gtest.h>

#include "NetworkCheck.h"

using namespace NetworkCheck;

TEST(NetworkCheck, FirewallProfile)
{
    Profile profile;
    EXPECT_EQ(Evaluate(profile), Access::NoRule);

    profile.allowTcp = true;
    EXPECT_EQ(Evaluate(profile), Access::NoRule);   // (AirPlay needs UDP as well)
    profile.allowUdp = true;
    EXPECT_EQ(Evaluate(profile), Access::Allowed);

    // a blocking rule wins over the allowing ones
    profile.blockRule = true;
    EXPECT_EQ(Evaluate(profile), Access::Blocked);
    profile.blockRule = false;
    profile.blockAllInbound = true;
    EXPECT_EQ(Evaluate(profile), Access::Blocked);

    // the firewall off: everything comes in
    profile.firewallOn = false;
    EXPECT_EQ(Evaluate(profile), Access::Allowed);

    Profile open;
    open.defaultInboundAllowed = true;
    EXPECT_EQ(Evaluate(open), Access::Allowed);
}

TEST(NetworkCheck, MainProblem)
{
    Result result;
    EXPECT_EQ(result.MainProblem(), Problem::None);     // (not checked)

    result.checked = true;
    EXPECT_EQ(result.MainProblem(), Problem::NoNetwork);

    result.connected = true;
    EXPECT_EQ(result.MainProblem(), Problem::None);

    result.vpn = true;
    EXPECT_EQ(result.MainProblem(), Problem::Vpn);

    // the firewall comes before the VPN
    result.otherAccess = Access::NoRule;
    EXPECT_EQ(result.MainProblem(), Problem::FirewallNoRule);

    // a public network: AirPlay isn't let in there
    result.publicNetwork = true;
    result.publicAccess = Access::NoRule;
    EXPECT_EQ(result.MainProblem(), Problem::PublicNetwork);

    // (unless it is)
    result.publicAccess = Access::Allowed;
    result.otherAccess = Access::Allowed;
    result.vpn = false;
    EXPECT_EQ(result.MainProblem(), Problem::None);

    // blocked on a public network: it's made private, the firewall isn't opened for public networks
    result.publicAccess = Access::Blocked;
    EXPECT_EQ(result.MainProblem(), Problem::PublicNetwork);

    result.publicNetwork = false;
    EXPECT_EQ(result.MainProblem(), Problem::None);     // (a block on public networks doesn't matter at home)
    result.otherAccess = Access::Blocked;
    EXPECT_EQ(result.MainProblem(), Problem::FirewallBlocked);
}

TEST(NetworkCheck, WhatCanBeFixed)
{
    EXPECT_TRUE(Result::CanFix(Problem::PublicNetwork));
    EXPECT_TRUE(Result::CanFix(Problem::FirewallBlocked));
    EXPECT_TRUE(Result::CanFix(Problem::FirewallNoRule));
    EXPECT_FALSE(Result::CanFix(Problem::Vpn));
    EXPECT_FALSE(Result::CanFix(Problem::NoNetwork));
    EXPECT_FALSE(Result::CanFix(Problem::None));
}

TEST(NetworkCheck, SummaryIsPlain)
{
    Result result;
    result.checked = true;
    result.connected = true;
    result.publicNetwork = true;
    result.publicAccess = Access::NoRule;
    result.vpn = true;
    result.vpnName = QStringLiteral("WireGuard Tunnel");
    const QString summary = result.Summary();
    EXPECT_TRUE(summary.contains(QStringLiteral("public"))) << summary.toStdString();
    EXPECT_TRUE(summary.contains(QStringLiteral("VPN: on"))) << summary.toStdString();
}

TEST(NetworkCheck, RunsOnThisPc)
{
    // (whatever the network is: no crash, a result)
    const Result result = Check(L"C:\\Program Files\\Sonora Play\\SonoraPlay.exe");
    EXPECT_FALSE(result.Summary().isEmpty());
}
