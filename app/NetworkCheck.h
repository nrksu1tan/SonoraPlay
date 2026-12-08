#pragma once

#include <QString>

#include <string>

//
// "Why doesn't my iPhone see Sonora Play?" answered before anyone asks: the network is public in Windows,
// Windows Firewall blocks (or doesn't allow) Sonora Play, a VPN is on, there's no network at all.
// Check() takes some 10-100 ms (COM, the firewall rules): call it on a worker thread.
// The fix runs elevated, in a second instance of Sonora Play (--fix-network).
//
namespace NetworkCheck
{
    enum class Problem
    {
        None,
        NoNetwork,          // no Wi-Fi or Ethernet connection
        FirewallBlocked,    // a rule blocks Sonora Play (e.g. "Cancel" in Windows' firewall question)
        PublicNetwork,      // the network is "public" in Windows: AirPlay isn't let in
        FirewallNoRule,     // Windows Firewall doesn't let Sonora Play in (no rule)
        Vpn                 // a VPN is on: iPhone often can't find the receiver then
    };

    // the access of Sonora Play in one firewall profile
    enum class Access
    {
        Allowed,
        NoRule,
        Blocked
    };

    struct Profile
    {
        bool    firewallOn{ true };
        bool    blockAllInbound{ false };
        bool    defaultInboundAllowed{ false };
        bool    blockRule{ false };     // an enabled inbound rule blocks Sonora Play (TCP, UDP or any protocol)
        bool    allowTcp{ false };      // an enabled inbound rule lets Sonora Play in (TCP or any)
        bool    allowUdp{ false };      // (UDP or any)
    };

    // pure: what a profile means for Sonora Play
    Access Evaluate(const Profile& profile) noexcept;

    struct Result
    {
        bool    checked{ false };       // the checks could run at all
        bool    connected{ false };     // a Wi-Fi or Ethernet connection with an IPv4 address
        bool    publicNetwork{ false }; // such a connection is on a network which is "public" in Windows
        Access  publicAccess{ Access::Allowed };    // Sonora Play in the public profile (if it's active)
        Access  otherAccess{ Access::Allowed };     // ... in the private and domain profiles (if active)
        bool    vpn{ false };
        QString vpnName;                // the VPN adapter, e.g. "WireGuard Tunnel"

        // the problem to show (the most important one), and its fix
        Problem MainProblem() const noexcept;
        static bool CanFix(Problem problem) noexcept;

        // for a bug report: "network: private | firewall: allowed | VPN: none"
        QString Summary() const;
    };

    // exePath: this exe (the firewall rules name it)
    Result Check(const std::wstring& exePath);

    // --fix-network (elevated): blocking rules of Sonora Play no longer apply to private and domain networks, and
    // Windows Firewall lets it in there (TCP and UDP). makePrivate (--fix-network=private, the button "Make it private"):
    // the public Wi-Fi and Ethernet networks become private before. Returns 0 on success.
    int RunFix(const std::wstring& exePath, bool makePrivate);

    // starts the fix: this exe with --fix-network, elevated (Windows asks); the process handle (wait and close it),
    // nullptr if it couldn't start (e.g. refused)
    void* StartFix(const std::wstring& exePath, bool makePrivate);
}
