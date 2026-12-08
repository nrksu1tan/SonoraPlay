#include "NetworkCheck.h"

#include <QStringList>

#include <spdlog/spdlog.h>

#include <WinSock2.h>
#include <Windows.h>
#include <iphlpapi.h>
#include <netfw.h>
#include <netlistmgr.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <set>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace NetworkCheck
{
    namespace
    {
        constexpr long ProfileTypes[] = { NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC };

        // COM on this thread for the scope (an apartment of another kind is fine, too)
        class ComScope
        {
        public:
            explicit ComScope(DWORD model)
                : m_result{ ::CoInitializeEx(nullptr, model) }
            {
            }
            ~ComScope()
            {
                if (SUCCEEDED(m_result))
                {
                    ::CoUninitialize();
                }
            }
            bool Usable() const noexcept
            {
                return SUCCEEDED(m_result) || m_result == RPC_E_CHANGED_MODE;
            }

        private:
            const HRESULT m_result;
        };

        std::wstring Lower(std::wstring text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            return text;
        }

        bool Contains(const std::wstring& lowerText, const wchar_t* lowerPart)
        {
            return lowerText.find(lowerPart) != std::wstring::npos;
        }

        // the full path, environment variables expanded, in lower case (to compare the rules' programs)
        std::wstring NormalizedPath(const std::wstring& path)
        {
            wchar_t expanded[MAX_PATH * 2]{};
            const DWORD length = ::ExpandEnvironmentStringsW(path.c_str(), expanded, static_cast<DWORD>(std::size(expanded)));
            std::wstring result = length > 0 && length <= std::size(expanded) ? std::wstring(expanded) : path;

            wchar_t full[MAX_PATH * 2]{};
            if (::GetFullPathNameW(result.c_str(), static_cast<DWORD>(std::size(full)), full, nullptr))
            {
                result = full;
            }
            return Lower(result);
        }

        struct Adapters
        {
            std::set<std::wstring>  physical;   // AdapterName ("{GUID}") of the Wi-Fi and Ethernet adapters which are up
            bool                    vpn{ false };
            std::wstring            vpnName;
        };

        bool HasIPv4(const IP_ADAPTER_ADDRESSES* adapter)
        {
            for (auto* address = adapter->FirstUnicastAddress; address; address = address->Next)
            {
                const SOCKADDR* socket = address->Address.lpSockaddr;

                if (socket && socket->sa_family == AF_INET)
                {
                    const auto* in = reinterpret_cast<const sockaddr_in*>(socket);
                    const auto first = in->sin_addr.S_un.S_un_b.s_b1;
                    const auto second = in->sin_addr.S_un.S_un_b.s_b2;

                    // (not 169.254.x.x: no DHCP, i.e. not really connected)
                    if (!(first == 169 && second == 254) && first != 127)
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        Adapters ListAdapters()
        {
            Adapters result;
            ULONG size = 16 * 1024;
            std::vector<unsigned char> buffer;
            ULONG status = ERROR_BUFFER_OVERFLOW;

            for (int attempt = 0; attempt < 3 && status == ERROR_BUFFER_OVERFLOW; ++attempt)
            {
                buffer.resize(size);
                status = ::GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                    nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
            }
            if (status != NO_ERROR)
            {
                return result;
            }
            // the adapter the internet goes through (a lookup in the routing table: nothing is sent)
            DWORD internetIndex = 0;
            {
                sockaddr_in probe{};
                probe.sin_family = AF_INET;
                probe.sin_addr.S_un.S_un_b = { 1, 1, 1, 1 };

                if (::GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&probe), &internetIndex) != NO_ERROR)
                {
                    internetIndex = 0;
                }
            }
            for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter; adapter = adapter->Next)
            {
                if (adapter->OperStatus != IfOperStatusUp || !HasIPv4(adapter))
                {
                    continue;
                }
                const std::wstring description = Lower(adapter->Description ? adapter->Description : L"");
                const bool virtualAdapter = Contains(description, L"virtual") || Contains(description, L"hyper-v") ||
                    Contains(description, L"vmware") || Contains(description, L"virtualbox") || Contains(description, L"loopback");
                const bool vpnAdapter = Contains(description, L"vpn") || Contains(description, L"wireguard") ||
                    Contains(description, L"openvpn") || Contains(description, L"tap-windows") || Contains(description, L"wintun") ||
                    Contains(description, L"anyconnect") || Contains(description, L"fortinet") || Contains(description, L"nordlynx") ||
                    adapter->IfType == IF_TYPE_PPP;
                // (mesh networks don't take the local network away)
                const bool mesh = Contains(description, L"tailscale") || Contains(description, L"zerotier");

                if (vpnAdapter && !mesh)
                {
                    // (only a VPN the internet goes through: Radmin VPN, Hamachi and the like only add a network)
                    if (!result.vpn && internetIndex != 0 && adapter->IfIndex == internetIndex)
                    {
                        result.vpn = true;
                        result.vpnName = adapter->FriendlyName ? adapter->FriendlyName : L"";
                    }
                    continue;
                }
                if ((adapter->IfType == IF_TYPE_ETHERNET_CSMACD || adapter->IfType == IF_TYPE_IEEE80211) && !virtualAdapter && !mesh)
                {
                    std::wstring name;

                    for (const char* c = adapter->AdapterName; c && *c; ++c)
                    {
                        name += static_cast<wchar_t>(std::towlower(static_cast<unsigned char>(*c)));
                    }
                    result.physical.insert(name);
                }
            }
            return result;
        }

        std::wstring GuidText(const GUID& guid)
        {
            wchar_t text[64]{};
            ::StringFromGUID2(guid, text, static_cast<int>(std::size(text)));
            return Lower(text);
        }

        // the networks of the Wi-Fi and Ethernet adapters: is one of them public? (and makes them private, if fix)
        bool PublicNetworks(const std::set<std::wstring>& physical, bool fix, bool& failed)
        {
            bool isPublic = false;
            ComPtr<INetworkListManager> manager;

            if (FAILED(::CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&manager))))
            {
                failed = true;
                return false;
            }
            ComPtr<IEnumNetworkConnections> connections;

            if (FAILED(manager->GetNetworkConnections(&connections)) || !connections)
            {
                failed = true;
                return false;
            }
            for (;;)
            {
                ComPtr<INetworkConnection> connection;
                ULONG fetched = 0;

                if (connections->Next(1, &connection, &fetched) != S_OK || fetched == 0)
                {
                    break;
                }
                GUID adapterId{};

                if (FAILED(connection->GetAdapterId(&adapterId)) || physical.find(GuidText(adapterId)) == physical.end())
                {
                    continue;
                }
                ComPtr<INetwork> network;
                NLM_NETWORK_CATEGORY category = NLM_NETWORK_CATEGORY_PRIVATE;

                if (FAILED(connection->GetNetwork(&network)) || !network || FAILED(network->GetCategory(&category)))
                {
                    continue;
                }
                if (category == NLM_NETWORK_CATEGORY_PUBLIC)
                {
                    isPublic = true;

                    if (fix)
                    {
                        const HRESULT hr = network->SetCategory(NLM_NETWORK_CATEGORY_PRIVATE);
                        spdlog::info("network check: made a public network private: 0x{:08X}", static_cast<unsigned>(hr));
                        failed = failed || FAILED(hr);
                    }
                }
            }
            return isPublic;
        }

        // the inbound rules of Windows Firewall for exePath, per profile; disables the blocking ones, if fix
        bool ReadFirewall(INetFwPolicy2* policy, const std::wstring& exePath, Profile profiles[3], bool fix, bool& failed)
        {
            for (int i = 0; i < 3; ++i)
            {
                VARIANT_BOOL on = VARIANT_TRUE;
                VARIANT_BOOL blockAll = VARIANT_FALSE;
                NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
                const auto type = static_cast<NET_FW_PROFILE_TYPE2>(ProfileTypes[i]);
                policy->get_FirewallEnabled(type, &on);
                policy->get_BlockAllInboundTraffic(type, &blockAll);
                policy->get_DefaultInboundAction(type, &action);
                profiles[i].firewallOn = on != VARIANT_FALSE;
                profiles[i].blockAllInbound = blockAll != VARIANT_FALSE;
                profiles[i].defaultInboundAllowed = action == NET_FW_ACTION_ALLOW;
            }
            ComPtr<INetFwRules> rules;

            if (FAILED(policy->get_Rules(&rules)) || !rules)
            {
                return false;
            }
            ComPtr<IUnknown> enumerator;

            if (FAILED(rules->get__NewEnum(&enumerator)) || !enumerator)
            {
                return false;
            }
            ComPtr<IEnumVARIANT> variants;

            if (FAILED(enumerator.As(&variants)))
            {
                return false;
            }
            const std::wstring exe = NormalizedPath(exePath);

            for (;;)
            {
                VARIANT item;
                ::VariantInit(&item);
                ULONG fetched = 0;

                if (variants->Next(1, &item, &fetched) != S_OK || fetched == 0)
                {
                    break;
                }
                ComPtr<INetFwRule> rule;

                if (item.vt == VT_DISPATCH && item.pdispVal)
                {
                    item.pdispVal->QueryInterface(IID_PPV_ARGS(&rule));
                }
                ::VariantClear(&item);

                if (!rule)
                {
                    continue;
                }
                NET_FW_RULE_DIRECTION direction = NET_FW_RULE_DIR_OUT;
                VARIANT_BOOL enabled = VARIANT_FALSE;

                if (FAILED(rule->get_Direction(&direction)) || direction != NET_FW_RULE_DIR_IN ||
                    FAILED(rule->get_Enabled(&enabled)) || enabled == VARIANT_FALSE)
                {
                    continue;
                }
                BSTR application = nullptr;

                if (FAILED(rule->get_ApplicationName(&application)) || !application)
                {
                    continue;
                }
                const bool ours = NormalizedPath(application) == exe;
                ::SysFreeString(application);

                if (!ours)
                {
                    continue;
                }
                long mask = 0;
                long protocol = NET_FW_IP_PROTOCOL_ANY;
                NET_FW_ACTION action = NET_FW_ACTION_ALLOW;
                rule->get_Profiles(&mask);
                rule->get_Protocol(&protocol);
                rule->get_Action(&action);

                const bool tcp = protocol == NET_FW_IP_PROTOCOL_TCP || protocol == NET_FW_IP_PROTOCOL_ANY;
                const bool udp = protocol == NET_FW_IP_PROTOCOL_UDP || protocol == NET_FW_IP_PROTOCOL_ANY;

                if (!tcp && !udp)
                {
                    continue;
                }
                // the fix: a blocking rule no longer applies to home networks (private, domain); on public ones it stays
                constexpr long HomeProfiles = NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_DOMAIN;

                if (action == NET_FW_ACTION_BLOCK && fix && (mask & HomeProfiles) != 0)
                {
                    const long rest = mask & NET_FW_PROFILE2_PUBLIC;
                    const HRESULT hr = rest == 0 ? rule->put_Enabled(VARIANT_FALSE) : rule->put_Profiles(rest);
                    spdlog::info("network check: a blocking firewall rule {}: 0x{:08X}", rest == 0 ? "switched off" : "limited to public networks",
                        static_cast<unsigned>(hr));
                    failed = failed || FAILED(hr);
                    mask = rest;
                }
                for (int i = 0; i < 3; ++i)
                {
                    if ((mask & ProfileTypes[i]) == 0)
                    {
                        continue;
                    }
                    if (action == NET_FW_ACTION_BLOCK)
                    {
                        profiles[i].blockRule = true;
                    }
                    else
                    {
                        profiles[i].allowTcp = profiles[i].allowTcp || tcp;
                        profiles[i].allowUdp = profiles[i].allowUdp || udp;
                    }
                }
            }
            return true;
        }

        Access Worse(Access a, Access b) noexcept
        {
            return static_cast<int>(a) > static_cast<int>(b) ? a : b;
        }

        const char* AccessText(Access access) noexcept
        {
            switch (access)
            {
            case Access::Allowed:   return "allowed";
            case Access::NoRule:    return "no rule";
            default:                return "blocked";
            }
        }
    }

    Access Evaluate(const Profile& profile) noexcept
    {
        if (!profile.firewallOn)
        {
            return Access::Allowed;
        }
        if (profile.blockAllInbound || profile.blockRule)
        {
            // (a blocking rule wins over every allowing one)
            return Access::Blocked;
        }
        if (profile.defaultInboundAllowed || (profile.allowTcp && profile.allowUdp))
        {
            return Access::Allowed;
        }
        return Access::NoRule;
    }

    Problem Result::MainProblem() const noexcept
    {
        if (!checked)
        {
            return Problem::None;
        }
        if (!connected)
        {
            return Problem::NoNetwork;
        }
        // a public network which doesn't let AirPlay in (no rule there, or a blocking one): it's made private,
        // the firewall isn't opened for public networks
        if (publicNetwork && publicAccess != Access::Allowed)
        {
            return Problem::PublicNetwork;
        }
        if (otherAccess == Access::Blocked)
        {
            return Problem::FirewallBlocked;
        }
        if (otherAccess == Access::NoRule)
        {
            return Problem::FirewallNoRule;
        }
        if (vpn)
        {
            return Problem::Vpn;
        }
        return Problem::None;
    }

    bool Result::CanFix(Problem problem) noexcept
    {
        return problem == Problem::FirewallBlocked || problem == Problem::PublicNetwork || problem == Problem::FirewallNoRule;
    }

    QString Result::Summary() const
    {
        if (!checked)
        {
            return QStringLiteral("network check: not available");
        }
        return QStringLiteral("Network: %1 | firewall: %2%3 | VPN: %4").arg(
            !connected ? QStringLiteral("not connected") : publicNetwork ? QStringLiteral("public") : QStringLiteral("private"),
            QString::fromLatin1(AccessText(otherAccess)),
            publicNetwork ? QStringLiteral(" (public: %1)").arg(QString::fromLatin1(AccessText(publicAccess))) : QString{},
            vpn ? QStringLiteral("on") : QStringLiteral("off"));
    }

    Result Check(const std::wstring& exePath)
    {
        Result result;
        const ComScope com(COINIT_MULTITHREADED);

        if (!com.Usable())
        {
            return result;
        }
        try
        {
            const Adapters adapters = ListAdapters();
            result.connected = !adapters.physical.empty();
            result.vpn = adapters.vpn;
            result.vpnName = QString::fromStdWString(adapters.vpnName);

            bool failed = false;
            result.publicNetwork = result.connected && PublicNetworks(adapters.physical, false, failed);

            ComPtr<INetFwPolicy2> policy;

            if (SUCCEEDED(::CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy))))
            {
                long current = 0;
                policy->get_CurrentProfileTypes(&current);
                Profile profiles[3];

                if (ReadFirewall(policy.Get(), exePath, profiles, false, failed))
                {
                    result.otherAccess = Access::Allowed;

                    for (int i = 0; i < 3; ++i)
                    {
                        const Access access = Evaluate(profiles[i]);

                        if (ProfileTypes[i] == NET_FW_PROFILE2_PUBLIC)
                        {
                            result.publicAccess = access;
                        }
                        else if (current & ProfileTypes[i])
                        {
                            result.otherAccess = Worse(result.otherAccess, access);
                        }
                    }
                }
            }
            result.checked = true;
        }
        catch (const std::exception& e)
        {
            spdlog::warn("network check failed: {}", e.what());
        }
        return result;
    }

    int RunFix(const std::wstring& exePath, bool makePrivate)
    {
        const ComScope com(COINIT_APARTMENTTHREADED);

        if (!com.Usable())
        {
            return 2;
        }
        bool failed = false;

        // the home network: private (only when that's what the button says)
        if (makePrivate)
        {
            const Adapters adapters = ListAdapters();
            PublicNetworks(adapters.physical, true, failed);
        }

        ComPtr<INetFwPolicy2> policy;

        if (FAILED(::CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy))))
        {
            return 3;
        }
        // no blocking rules (switched off), then: allowed in private and domain networks
        Profile profiles[3];
        ReadFirewall(policy.Get(), exePath, profiles, true, failed);
        const Profile& privateProfile = profiles[1];

        ComPtr<INetFwRules> rules;

        if (FAILED(policy->get_Rules(&rules)) || !rules)
        {
            return 4;
        }
        for (const long protocol : { static_cast<long>(NET_FW_IP_PROTOCOL_TCP), static_cast<long>(NET_FW_IP_PROTOCOL_UDP) })
        {
            if ((protocol == NET_FW_IP_PROTOCOL_TCP && privateProfile.allowTcp) || (protocol == NET_FW_IP_PROTOCOL_UDP && privateProfile.allowUdp))
            {
                continue;
            }
            ComPtr<INetFwRule> rule;

            if (FAILED(::CoCreateInstance(__uuidof(NetFwRule), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&rule))))
            {
                failed = true;
                continue;
            }
            // (the name of the installer's rules)
            BSTR name = ::SysAllocString(L"Sonora Play");
            BSTR description = ::SysAllocString(L"AirPlay receiver: lets the iPhone, iPad and Mac connect");
            BSTR application = ::SysAllocString(exePath.c_str());
            rule->put_Name(name);
            rule->put_Description(description);
            rule->put_ApplicationName(application);
            rule->put_Protocol(protocol);
            rule->put_Direction(NET_FW_RULE_DIR_IN);
            rule->put_Action(NET_FW_ACTION_ALLOW);
            rule->put_Profiles(NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_DOMAIN);
            rule->put_Enabled(VARIANT_TRUE);
            const HRESULT hr = rules->Add(rule.Get());
            ::SysFreeString(name);
            ::SysFreeString(description);
            ::SysFreeString(application);
            spdlog::info("network check: added a firewall rule: 0x{:08X}", static_cast<unsigned>(hr));
            failed = failed || FAILED(hr);
        }
        return failed ? 1 : 0;
    }

    void* StartFix(const std::wstring& exePath, bool makePrivate)
    {
        SHELLEXECUTEINFOW info{ sizeof(info) };
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"runas";
        info.lpFile = exePath.c_str();
        info.lpParameters = makePrivate ? L"--fix-network=private" : L"--fix-network";
        info.nShow = SW_HIDE;

        if (!::ShellExecuteExW(&info) || !info.hProcess)
        {
            spdlog::info("network check: the fix didn't start ({})", ::GetLastError());
            return nullptr;
        }
        return info.hProcess;
    }
}
