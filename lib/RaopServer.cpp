#include "RaopServer.h"
#include "base64.h"
#include "crypto.h"
#include "Trim.h"
#include "HairTunes.h"
#include <spdlog/spdlog.h>
#include "libutils.h"
#include "definitions.h"
#include <stdlib.h>
#include <cmath>

// several connections may be open at the same time (e.g. AirPlay 2 senders keep their connection open
// and probe with additional connections); the request handling itself is serialized by m_mtxRequest.
// An open connection occupies its worker thread, there are more threads than MaxConnections,
// so that further connections are rejected right away instead of waiting for a thread
#define CPPHTTPLIB_THREAD_POOL_COUNT 20
#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib/httplib_raop.h"

#include <future>
#include <functional>
#include <condition_variable>
#include <thread>
#include <list>
#include "dnssd.h"
#include "airplay2/Ap2AudioSession.h"
#include "airplay2/SecureChannel.h"

using namespace std;
using namespace literals;

static bool DigestOk(const httplib::Request& request, const string& password, const string& nonce, const string& realm, bool& stale);

namespace
{
	// connection limits (the RTSP port is reachable by anyone on the LAN); each connection may hold
	// an AirPlay 2 event thread and listening socket and a session with several threads
	constexpr size_t	MaxConnections = 16;
	constexpr size_t	MaxConnectionsPerAddress = 6;
	// idle timeouts [s]: an AirPlay 2 sender posts /feedback every 2 s while streaming, an AirPlay 1
	// sender may send nothing for a long time, so its connection is kept as long as its session is active
	constexpr time_t	IdleTimeoutAirPlay2 = 60;
	constexpr time_t	IdleTimeoutWithoutSession = 300;
	constexpr size_t	MaxPayloadLength = 16 * 1024 * 1024;	// artwork (SET_PARAMETER image/*) may have several MB

	// state of one RTSP connection
	struct ConnectionState
	{
		std::shared_ptr<AirPlay2::Connection>	airPlay2;
		bool									airPlay1Session{ false }; // ANNOUNCE or SETUP (AirPlay 1) seen
		std::weak_ptr<IAudioSession>			airPlay1Decoder;          // AirPlay 1 session set up on this connection
		std::string								nonce;                    // digest authentication nonce of this connection
	};

	// true if the connection owns the audio session (i.e. it has set it up); the caller holds m_mtxDecoder
	bool OwnsSession(const shared_ptr<ConnectionState>& state, const shared_ptr<IAudioSession>& decoder)
	{
		if (!state || !decoder)
		{
			return false;
		}
		if (state->airPlay1Decoder.lock() == decoder)
		{
			return true;
		}
		return state->airPlay2 && state->airPlay2->Session() == decoder;
	}

	// calls fn for each non-empty line (no regular expressions on untrusted input)
	template <typename F>
	void ForEachLine(const string& text, F&& fn)
	{
		size_t pos = 0;

		while (pos < text.size())
		{
			size_t eol = text.find_first_of("\r\n", pos);

			if (eol == string::npos)
			{
				eol = text.size();
			}
			if (eol > pos)
			{
				fn(text.substr(pos, eol - pos));
			}
			pos = eol + 1;
		}
	}

	// splits "key: value", returns false if the key or the value is empty
	bool SplitKeyValue(const string& line, string& key, string& value)
	{
		const auto colon = line.find(':');

		if (colon == string::npos)
		{
			return false;
		}
		key = line.substr(0, colon);
		value = line.substr(colon + 1);

		Trim(key, " \t"s);
		Trim(value, " \t"s);

		return !key.empty() && !value.empty();
	}

	// "start/current/end" RTP timestamps of a progress parameter
	bool ParseProgress(const string& s, uint64_t (&values)[3])
	{
		size_t count = 0;
		size_t i = 0;

		while (i < s.size() && count < 3)
		{
			if (!isdigit(static_cast<unsigned char>(s[i])))
			{
				++i;
				continue;
			}
			uint64_t value = 0;

			for (; i < s.size() && isdigit(static_cast<unsigned char>(s[i])); ++i)
			{
				if (value > (numeric_limits<uint64_t>::max() - 9) / 10)
				{
					return false;
				}
				value = value * 10 + static_cast<uint64_t>(s[i] - '0');
			}
			values[count++] = value;
		}
		return count == 3;
	}

	int ClampToInt(uint64_t value)
	{
		// leave headroom for adding the elapsed time (see GetProgress)
		constexpr uint64_t maxValue = static_cast<uint64_t>(numeric_limits<int>::max() / 2);

		return static_cast<int>(min(value, maxValue));
	}

	// AirPlay 2 encrypted control channel
	class EncryptedFilter : public httplib::StreamFilter
	{
	public:
		explicit EncryptedFilter(AirPlay2::SecureChannel&& channel)
			: m_channel(move(channel))
		{
		}

		ssize_t read(httplib::Stream& raw, char* ptr, size_t size) override
		{
			// after a decryption (authentication) failure the channel is unusable:
			// the read fails, so the connection gets closed
			if (m_failed)
			{
				return -1;
			}
			while (m_plain.size() == m_offset)
			{
				m_plain.clear();
				m_offset = 0;

				char buffer[4096];
				const auto n = raw.read(buffer, sizeof(buffer));

				if (n <= 0)
				{
					return n;
				}
				if (!m_channel.Decrypt(reinterpret_cast<const uint8_t*>(buffer), static_cast<size_t>(n), m_plain))
				{
					spdlog::error("AirPlay2: failed to decrypt the control channel");
					m_failed = true;
					m_plain.clear();
					m_offset = 0;
					return -1;
				}
			}
			const size_t n = min(size, m_plain.size() - m_offset);
			memcpy(ptr, m_plain.data() + m_offset, n);
			m_offset += n;
			return static_cast<ssize_t>(n);
		}

		ssize_t write(httplib::Stream& raw, const char* ptr, size_t size) override
		{
			string encrypted;
			m_channel.Encrypt(reinterpret_cast<const uint8_t*>(ptr), size, encrypted);

			size_t offset = 0;

			while (offset < encrypted.size())
			{
				const auto n = raw.write(encrypted.data() + offset, encrypted.size() - offset);

				if (n <= 0)
				{
					return -1;
				}
				offset += static_cast<size_t>(n);
			}
			return static_cast<ssize_t>(size);
		}

		bool has_buffered_data() const override
		{
			return !m_failed && m_offset < m_plain.size();
		}

	private:
		bool					m_failed{ false };
		AirPlay2::SecureChannel	m_channel;
		string					m_plain;
		size_t					m_offset{ 0 };
	};

	shared_ptr<ConnectionState> GetConnectionState(const httplib::Request& request)
	{
		if (!request.connection)
		{
			return {};
		}
		if (!request.connection->user_data)
		{
			request.connection->user_data = make_shared<ConnectionState>();
		}
		return static_pointer_cast<ConnectionState>(request.connection->user_data);
	}

	// AirPlay 2 sessions are owned by their connection as well, so they must be stopped explicitly
	void StopSession(const shared_ptr<IAudioSession>& session) noexcept
	{
		if (auto ap2Session = dynamic_pointer_cast<AirPlay2::Ap2AudioSession>(session))
		{
			ap2Session->Stop();
		}
	}
}

RaopServer::RaopServer(SharedPtr<IValueCollection> config, SharedPtr<DnsSD> dnsSD, IRaopEvents* raopEvents /*= nullptr*/)
	: m_srvHttp{ make_unique<httplib::Server>() }
	, m_serviceDisabled{ false }
	, m_config{ config }
	, m_dnsSD{ move(dnsSD) }
	, m_rsa{ make_unique<Crypto::Rsa>() }
	, m_clients{ MakeShared<ValueCollection>() }
	, m_raopEvents{ raopEvents }
	, m_metaInfo{ !VariantValue::Key("NoMetaInfo").TryGet<bool>(config).value_or(false) ||
					VariantValue::Key("ForceMetaInfo").TryGet<bool>(config).value_or(false) }
	, m_airPlay2{ make_unique<AirPlay2::Service>(config, this) }
{
	assert(m_config.IsValid());
	assert(m_clients.IsValid());
	assert(m_dnsSD.IsValid());

	// the wide API: the ANSI one replaces characters outside the code page (e.g. Cyrillic names) with '?'
	wchar_t buf[256]{};
	DWORD sz = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));

	if (::GetComputerNameW(buf, &sz))
	{
		m_hostName = CW2AEX(wstring(buf, sz), CP_UTF8);
	}
	else
	{
		assert(false);
	}
	spdlog::info("hostname: {}", m_hostName);

	// create the client-collection
	VariantValue::Key("RaopClients").Set(m_config, m_clients);
	m_httpServerThread = make_unique<thread>([this]() { Run(); });
}

RaopServer::~RaopServer()
{
	if (m_srvHttp)
	{
		m_srvHttp->stop();
	}

	if (m_httpServerThread && m_httpServerThread->joinable())
	{
		try
		{
			m_httpServerThread->join();
		}
		catch (...)
		{
			assert(false);
		}
	}
	// destroy the client-collection
	VariantValue::Key("RaopClients").Remove(m_config);
}

SharedPtr<IValueCollection> RaopServer::GetClient(const std::string& remoteAddr)
{
	return GetClient(remoteAddr, false);
}

uint32_t RaopServer::GetErrorCode() const noexcept
{
	return m_errorState;
}

SharedPtr<IValueCollection> RaopServer::GetClient(const string& remoteAddr, bool create)
{
	// try to get client from the client-collection by remote address
	auto client = VariantValue::Key(remoteAddr).TryGet<SharedPtr<IValueCollection>>(m_clients);

	// create a new client in case it doesn't exist yet
	if (!client.has_value() && create)
	{
		const VariantValue::Key id("ID");

		// create a client object where the ID is the "remote address"
		client = MakeShared<ValueCollection>(ValueCollection::ValueType{ id , remoteAddr });
		assert(id.Get<string>(client.value()) == remoteAddr);
		
		// insert new client into our collection
		VariantValue::Key(remoteAddr).Set(m_clients, client.value());
	}
	// an unknown client results in an invalid pointer (instead of std::bad_optional_access)
	return client.has_value() ? move(client.value()) : SharedPtr<IValueCollection>{};
}

bool RaopServer::RemoveClient(const string& remoteAddr) noexcept
{
	const VariantValue::Key client(remoteAddr);

	// remove client from collection
	if (m_clients->Has(client))
	{
		m_clients->Remove(client);
		return true;
	}
	return false;
}

void RaopServer::BeginSession(const string& client)
{
	bool otherSender = false;
	{
		const lock_guard<mutex> guard(m_mtxDacp);
		otherSender = !m_sessionClient.empty() && m_sessionClient != client;
		m_sessionClient = client;
	}
	if (otherSender && m_raopEvents)
	{
		// the previous sender's title, artist and cover don't belong to the new one (it may send none)
		spdlog::debug("new sender {}: clearing the track info", client);
		m_raopEvents->OnSetCurrentDmapInfo(DmapInfo{});
		m_raopEvents->OnSetCurrentImage(nullptr, 0, "NONE"s);
	}
}

void RaopServer::OnSenderDetails(const string& /*remoteAddr*/, const string& details)
{
	// (printable ASCII only, short: it ends up in a bug report)
	string clean;

	for (const char c : details)
	{
		if (c >= 0x20 && c < 0x7F && clean.size() < 120)
		{
			clean += c;
		}
	}
	const lock_guard<mutex> guard(m_mtxDacp);
	m_senderDetails = move(clean);
}

string RaopServer::GetSenderDetails() const
{
	const lock_guard<mutex> guard(m_mtxDacp);
	return m_senderDetails;
}

void RaopServer::OnSessionStarted(const shared_ptr<AirPlay2::Ap2AudioSession>& session)
{
	if (session)
	{
		BeginSession(session->GetClientID());
	}
	shared_ptr<IAudioSession> previous;
	{
		const lock_guard<shared_mutex> guard(m_mtxDecoder);
		previous = move(m_decoder);
		m_decoder = session;

		// (its own progress comes with its metadata)
		m_duration = 0;
		m_position = 0;
	}
	if (previous)
	{
		previous->Flush();
		StopSession(previous);
	}
}

void RaopServer::OnSessionEnded(const shared_ptr<AirPlay2::Ap2AudioSession>& session)
{
	shared_ptr<IAudioSession> previous;
	{
		const lock_guard<shared_mutex> guard(m_mtxDecoder);

		if (m_decoder == session)
		{
			previous = move(m_decoder);
			m_decoder.reset();
		}
	}
	if (previous)
	{
		previous->Flush();
	}
}

void RaopServer::OnDacp(const string& dacpID, const string& activeRemote, const string& remoteAddr)
{
	const string key = dacpID + "|"s + activeRemote + "|"s + remoteAddr;

	if (m_raopEvents)
	{
		{
			const lock_guard<mutex> guard(m_mtxDacp);

			if (key == m_lastDacp)
			{
				return;
			}
			m_lastDacp = key;
		}
		m_raopEvents->OnSetCurrentDacpID(DacpID{ HexToInteger(dacpID), m_hostName, remoteAddr, activeRemote, 0 });
	}
}

void RaopServer::OnRemoteControl(const string& remoteAddr, bool available)
{
	if (!m_raopEvents)
	{
		return;
	}
	const string key = "ap2|"s + remoteAddr;
	{
		const lock_guard<mutex> guard(m_mtxDacp);

		if (available)
		{
			m_lastDacp = key;
		}
		else if (m_lastDacp == key)
		{
			m_lastDacp.clear();
		}
		else
		{
			// another sender has taken over in the meantime
			return;
		}
	}
	if (available && VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false))
	{
		// media control is switched off (as with AirPlay 1, where the DACP browser isn't started)
		spdlog::info("AirPlay2: remote control of {} not offered (media control is disabled)", remoteAddr);
		m_raopEvents->OnSetCurrentDacpID(DacpID{});
		return;
	}
	if (available)
	{
		spdlog::info("AirPlay2: remote control of {} available", remoteAddr);
		// there is no DACP ID with AirPlay 2: derive a non-zero ID from the address so the UI can identify the sender
		const uint64_t id = static_cast<uint64_t>(hash<string>{}(key)) | 1;
		m_raopEvents->OnSetCurrentDacpID(DacpID{ id, m_hostName, remoteAddr, ""s, 0, true });
	}
	else
	{
		spdlog::info("AirPlay2: remote control of {} no longer available", remoteAddr);
		m_raopEvents->OnSetCurrentDacpID(DacpID{});
	}
}

bool RaopServer::SendAirPlay2Command(const string& cmd) noexcept
{
	try
	{
		if (cmd == "volumeup" || cmd == "volumedown")
		{
			// MediaRemote has no volume command: adjust our own volume (16 steps over 30 dB like the sender's slider)
			constexpr int64_t step = 1875;
			int64_t volume = VariantValue::Key("Volume").TryGet<int64_t>(m_config).value_or(0);

			if (cmd == "volumeup")
			{
				volume = volume < -30000 ? -30000 : min<int64_t>(volume + step, 0);
			}
			else
			{
				volume = volume - step < -30000 ? -144000 : volume - step;
			}
			VariantValue::Key("Volume").Set(m_config, volume);
			spdlog::debug("AirPlay2: volume set to {} millidB", volume);
			return true;
		}
		if (VariantValue::Key("NoMediaControl").TryGet<bool>(m_config).value_or(false))
		{
			// (the setting may have been changed while the sender is connected)
			spdlog::debug("AirPlay2: \"{}\" not sent, media control is disabled", cmd);
			return false;
		}
		return m_airPlay2->SendRemoteCommand(cmd);
	}
	catch (const exception& e)
	{
		spdlog::error("AirPlay2: failed to send \"{}\": {}", cmd, e.what());
	}
	return false;
}

bool RaopServer::IsPlaying() const noexcept
{
	const shared_lock<shared_mutex> guard(m_mtxDecoder);

	if (m_decoder)
	{
		return m_decoder->IsPlaying();
	}
	return false;
}

bool RaopServer::GetProgress(int& duration, int& position, string& clientID) const noexcept
{
	const shared_lock<shared_mutex> guard(m_mtxDecoder);

	if (m_decoder)
	{
		try
		{
			clientID = m_decoder->GetClientID();
		}
		catch (...)
		{
		}

		duration = m_duration;
		position = m_position + m_decoder->GetProgressTime();
		return true;
	}
	return false;
}

string RaopServer::GetConnectionInfo() const noexcept
{
	try
	{
		const shared_lock<shared_mutex> guard(m_mtxDecoder);

		if (m_decoder)
		{
			return m_decoder->GetConnectionInfo();
		}
	}
	catch (...)
	{
	}
	return {};
}

bool RaopServer::EnableServer(bool enable) noexcept
{
	m_serviceDisabled = !enable;

	const shared_lock<shared_mutex> guard(m_mtxDecoder);
	return !!m_decoder;
}

void RaopServer::Run() noexcept
{
	mutex browseMutex;
	bool browseStop = false;
	condition_variable browseCondition;
	thread browseThread;
	// declared outside of the try block: the browse thread uses it until it's joined below
	bool browseForce = false;

	try
	{
		browseThread = thread([&]() noexcept {
			unique_lock<mutex> guard{ browseMutex };

			while(!browseStop)
			{
				if (!browseForce)
				{
					browseCondition.wait_for(guard, 60s);
				
					if (browseStop)
					{
						return;
					}
				}
				browseForce = false;

				if (!m_dnsSD->UsesAppleBonjour())
				{
					// in this case ... we don't need to query periodically
					continue;
				}
				guard.unlock();

				try
				{
					class BrowserEvents
						: public IDnsSDEvents
					{
						private:
							const SharedPtr<DnsSD> m_dnsSD;
							mutex m_mtx;
							list<pair<DnsHandlePtr, Service>> m_servicesToResolve;
						
						public:
							BrowserEvents(const SharedPtr<DnsSD>& dnsSD)
								: m_dnsSD{ dnsSD }
							{
								assert(m_dnsSD);
							}

							~BrowserEvents()
							{
								list<pair<DnsHandlePtr, Service>> dropList;
								{
									const lock_guard<mutex> guard{ m_mtx };
									swap(dropList, m_servicesToResolve);
								}
							}

						protected:
							void OnDNSServiceBrowseReply(
									bool registered,
									uint32_t interfaceIndex,
									const char* serviceName,
									const char* regtype,
									const char* replyDomain) noexcept override
							{
								try
								{
									Service s{ interfaceIndex, serviceName, regtype, replyDomain };
#if 0
									spdlog::debug("{} raop service {} with type {}", 
										registered ? "registered"s : "unregistered"s, 
										s.m_serviceName, 
										s.m_regtype);
#endif
									if (registered)
									{
										auto h = m_dnsSD->ResolveService(s.m_interfaceIndex, s.m_serviceName, s.m_regtype, s.m_replyDomain, this);

										if (h->Succeeded())
										{
											const lock_guard<mutex> guard{ m_mtx };
											m_servicesToResolve.emplace_back(move(h), move(s));
										}
										else
										{
											spdlog::error("failed to resolve service {}", s.m_serviceName);
										}
									}
								}
								catch(const exception& e)
								{
									spdlog::error("exception during raop service browsing reply: {}", e.what());
								}
							}

							void OnServiceResolved(
								void*,
								const unsigned char*,
								uint16_t,
								const char* hosttarget,
								const char*,
								uint16_t port) noexcept override
							{
#if 0								
								try
								{
									string hostName = hosttarget ? hosttarget : ""s;

									// try calculate the host name by chance
									Trim(hostName, "."s);
									spdlog::debug("resolved raop service {} on port {}", hostName, port);
								}
								catch(...)
								{
								}
#endif
							}
					} browseEvents{ m_dnsSD };
					const auto handle = m_dnsSD->BrowseForService("_raop._tcp", &browseEvents);

					if (handle->Succeeded())
					{
						guard.lock();

						if (!browseStop)
						{
							// wait for browse events
							browseCondition.wait_for(guard, 3s);
						}
						guard.unlock();
					}
				}
				catch(const exception& e)
				{
					spdlog::error("exception during raop service browsing: {}", e.what());
				}

				guard.lock();
			}
		});
		spdlog::info("Started Raop Browser");

		// unlimited number of requests per connection; a new connection has to start its first request within a few
		// seconds, afterwards it's closed when it has been idle for its idle timeout (IdleTimeoutWithoutSession by default),
		// except while it owns an active AirPlay 1 session (lifetime is being controlled by the client)
		m_srvHttp->set_keep_alive_max_count(numeric_limits<size_t>::max());
		m_srvHttp->set_keep_alive_timeout(IdleTimeoutWithoutSession);
		m_srvHttp->set_payload_max_length(MaxPayloadLength);
		m_srvHttp->set_max_connections(MaxConnections);
		m_srvHttp->set_max_connections_per_address(MaxConnectionsPerAddress);

		// setup "get" handler for http
		m_srvHttp->Get(".+"s, [&](const httplib::Request& request, httplib::Response& response)
			{
				const lock_guard<mutex> requestGuard(m_mtxRequest);

				try
				{
#if defined(_DEBUG) && 0
					if (request.method != "OPTIONS"s)
					{
						string header;
						for (const auto& hh : request.headers)
						{
							header += (hh.first + ":"s + hh.second + "\n"s);
						}
						if (request.method == "ANNOUNCE"s ||
							request.method == "SETUP"s ||
							request.method == "RECORD"s ||
							CopyToLower(request.get_header_value("content-type"s)).find("text"s) != string::npos)
						{
							header += "\n"s;
							header += request.body;
						}
						spdlog::info("--------\n{}\n{}\n", request.method, header);
					}
#endif
					response.version = request.version;

					response.set_header("CSeq"s, request.get_header_value("CSeq"s));
					response.set_header("Audio-Jack-Status"s, "connected; type=analog"s);
					response.set_header("Server"s, "AirTunes/105.1"s);

					const auto connectionState = GetConnectionState(request);

					if (request.connection_closed_request && connectionState && connectionState->airPlay2)
					{
						// the connection has been closed: end its AirPlay 2 session
						m_airPlay2->OnConnectionClosed(*connectionState->airPlay2);
					}
					if (!request.connection_closed_request && connectionState && m_airPlay2->IsEnabled())
					{
						if (!connectionState->airPlay2)
						{
							connectionState->airPlay2 = m_airPlay2->CreateConnection();
						}
						auto& ap2Connection = *connectionState->airPlay2;

						AirPlay2::Request ap2Request;
						ap2Request.method = request.method;
						ap2Request.path = request.path;
						ap2Request.remoteAddr = request.remote_addr;
						ap2Request.localAddr = request.local_addr;

						for (const auto& header : request.headers)
						{
							ap2Request.headers[CopyToLower(header.first)] = header.second;
						}

						if (m_airPlay2->IsAirPlay2Request(ap2Connection, ap2Request))
						{
							if (request.method == "SETUP"s && m_serviceDisabled)
							{
								response.status = 503; // Service Unavailable
								return;
							}
							ap2Request.body = request.body;

							AirPlay2::Response ap2Response;

							if (m_airPlay2->Handle(ap2Connection, ap2Request, ap2Response))
							{
								response.status = ap2Response.status;

								for (const auto& header : ap2Response.headers)
								{
									response.headers.erase(header.first);
									response.set_header(header.first, header.second);
								}
								if (!ap2Response.body.empty() || !ap2Response.contentType.empty())
								{
									response.set_content(ap2Response.body, ap2Response.contentType.c_str());
								}
								AirPlay2::Bytes secret;

								if (ap2Connection.TakeEncryptionSecret(secret))
								{
									// the response is sent unencrypted, everything afterwards is encrypted
									request.connection->pending_filter = make_shared<EncryptedFilter>(AirPlay2::SecureChannel::ForControl(secret));

									// a paired AirPlay 2 sender: posts /feedback every 2 s while streaming
									request.connection->idle_timeout_sec = IdleTimeoutAirPlay2;
								}
								return;
							}
						}
					}

					if (request.has_header("Apple-Challenge"s))
					{
						const string strChallenge = request.get_header_value("Apple-Challenge"s);

						const auto challenge = Base64::Decode(strChallenge);

						// the challenge has 16 bytes (the signed data must fit into 64 bytes)
						if (!challenge.empty() && challenge.size() <= 32)
						{
							const auto hwAddr = VariantValue::Key("HWaddress").Get<vector<uint8_t>>(m_config);

							auto appleResponse = MakeShared<BlobStream>();

							appleResponse->Write(challenge.data(), static_cast<ULONG>(challenge.size()), nullptr);
							appleResponse->Write(request.localIPAddr.data(), static_cast<ULONG>(request.localIPAddr.size()), nullptr);
							appleResponse->Write(hwAddr.data(), static_cast<ULONG>(hwAddr.size()), nullptr);
							const size_t size = appleResponse->GetSize();

							assert(size <= 64);

							if (size < 32)
							{
								appleResponse->SetSize(ToULargeInteger(32));
							}
							auto strAppleResponse = Base64::Encode(m_rsa->Sign(appleResponse->GetBuffer()));

							TrimRight(strAppleResponse, "=\r\n"s);

							response.set_header("Apple-Response"s, strAppleResponse);
						}
					}
					auto hasPassword = VariantValue::Key("HasPassword").TryGet<bool>(m_config);

					// the TEARDOWN which is synthesized when a connection has been closed carries no credentials
					// (it can't be sent by a client): it must be able to end the connection's session
					if (hasPassword.has_value() && hasPassword.value() && !request.connection_closed_request)
					{
						auto password = VariantValue::Key("Password").TryGet<string>(m_config);

						if (password.has_value())
						{
							const string realm = VariantValue::Key("APname").Get<string>(m_config);
							bool stale = false;

							// the nonce is issued per connection (a captured response can't be replayed on another connection)
							if (!connectionState || connectionState->nonce.empty() ||
								!DigestOk(request, password.value(), connectionState->nonce, realm, stale))
							{
								string nonce = EncodeToHex(Crypto::RandomBytes(16), true);

								if (connectionState)
								{
									if (connectionState->nonce.empty())
									{
										connectionState->nonce = nonce;
									}
									else
									{
										nonce = connectionState->nonce;
									}
								}
								auto wwwAuthenticate = "Digest realm=\""s
									+ realm
									+ "\", nonce=\""s
									+ nonce
									+ "\""s;

								if (stale)
								{
									// correct credentials, but for another nonce: the client may retry without asking the user
									wwwAuthenticate += ", stale=true"s;
								}
								response.set_header("WWW-Authenticate"s, wwwAuthenticate);
								response.status = 401; // "Unauthorized"
								return;
							}
						}
					}
					// the log (for bug reports): what a sender asks for, in which order, on which connection
					// (AirPlay 2 senders come here with the volume and the progress, too; not the track info and the covers:
					// they come with every track and say nothing about the sound)
					if (request.method != "OPTIONS"s && request.method != "GET_PARAMETER"s && request.method != "POST"s &&
						request.method != "GET"s &&
						(request.method != "SET_PARAMETER"s || ToLower(request.get_header_value("content-type"s)) == "text/parameters"s))
					{
						string detail;

						// (what the sender has sent: short and printable ASCII only, the line ends up in a bug report)
						const auto printable = [](string text)
						{
							text.resize(min<size_t>(text.size(), 80));

							for (char& c : text)
							{
								if (c < 0x20 || c >= 0x7F)
								{
									c = ' ';
								}
							}
							return text;
						};
						if (request.connection_closed_request)
						{
							detail += " (the connection was closed)"s;
						}
						if (request.has_header("RTP-Info"s))
						{
							detail += " | "s + printable(request.get_header_value("RTP-Info"s));
						}
						if (request.method == "SET_PARAMETER"s)
						{
							const string contentType = ToLower(request.get_header_value("content-type"s));

							if (contentType == "text/parameters"s)
							{
								// "volume: -20.5", "progress: 1/2/3"
								detail += " | "s + printable(request.body.substr(0, 80));
							}
							else
							{
								detail += " | "s + printable(contentType) + ", "s + to_string(request.body.size()) + " bytes"s;
							}
						}
						spdlog::info("RTSP: {} on connection {:04x}{}", printable(request.method),
							static_cast<unsigned>(reinterpret_cast<uintptr_t>(connectionState.get()) >> 4) & 0xffffu, detail);
					}
					if (request.method == "OPTIONS"s)
					{
						if (m_airPlay2->IsEnabled())
						{
							response.set_header("Public"s, "ANNOUNCE, SETUP, RECORD, PAUSE, FLUSH, FLUSHBUFFERED, TEARDOWN, OPTIONS, POST, GET, PUT, GET_PARAMETER, SET_PARAMETER, SETPEERS, SETPEERSX, SETRATEANCHORTIME"s);
						}
						else
						{
							response.set_header("Public"s, "ANNOUNCE, SETUP, RECORD, PAUSE, FLUSH, TEARDOWN, OPTIONS, GET_PARAMETER, SET_PARAMETER, POST, GET"s);
						}
					}
					else if (request.method == "GET_PARAMETER"s)
					{
						if (request.body.find("olume"s) != string::npos)
						{
							const Variant volume = VariantValue::Key("Volume").Get<double>(m_config) / 1000.;
							string strVolume = VariantValue::Get<string>(volume);

							if (GetFloatingPointSeparator() != '.')
							{
								const auto fp = strVolume.find(GetFloatingPointSeparator());

								if (fp != string::npos)
								{
									strVolume[fp] = '.';
								}
							}
							response.set_content("volume: "s + strVolume + "\r\n"s, "text/parameters"s);
						}
					}
					else if (request.method == "SET_PARAMETER"s)
					{
						// only the connection which has set up the current session may change it
						// (the volume is also accepted if there's no session at all)
						bool hasSession = false;
						bool ownsSession = false;
						{
							const shared_lock<shared_mutex> guard(m_mtxDecoder);

							hasSession = !!m_decoder;
							ownsSession = OwnsSession(connectionState, m_decoder);
						}

						// we need a content-type
						if (request.has_header("content-type"s))
						{
							// unify the content-type to lowercase characters
							const auto contentType = ToLower(request.get_header_value("content-type"s));

							// now, check several content-types which we support...
							if (contentType == "application/x-dmap-tagged"s)
							{
								// title info (album, track and artist)
								// https://openairplay.github.io/airplay-spec/audio/metadata.html
								if (!ownsSession)
								{
									spdlog::debug("ignoring metadata of {}: not the owner of the session", request.remote_addr);
									response.status = 455; // Method Not Valid in This State
								}
								else if (!request.body.empty() && m_raopEvents)
								{
									DmapInfo dmapInfo;

									try
									{
										// extract title info from request-body
										if (0 == dmap_parse(&dmapInfo, request.body.c_str(), request.body.length()))
										{
											// send title info to callback receiver
											m_raopEvents->OnSetCurrentDmapInfo(move(dmapInfo));
										}
									}
									catch (const exception& e)
									{
										spdlog::error("exception while parsing dmap: {}", e.what());
									}
								}
							}
							else if (contentType == "text/parameters"s)
							{
								// progress- and/or volume-information ("key: value" lines)
								map<string, string, httplib::detail::ci> mapKeyValue;

								ForEachLine(request.body, [&mapKeyValue](const string& line)
									{
										string key;
										string value;

										if (SplitKeyValue(line, key, value))
										{
											mapKeyValue[key] = move(value);
										}
									});

								auto i = mapKeyValue.find("volume"s);

								if (i != mapKeyValue.end())
								{
									if (hasSession && !ownsSession)
									{
										spdlog::debug("ignoring volume of {}: not the owner of the session", request.remote_addr);
										response.status = 455; // Method Not Valid in This State
									}
									else
									{
										const Variant varVolume = i->second;
										const double volVal = VariantValue::Get<double>(varVolume);

										// llround of NaN/inf is undefined
										if (!std::isfinite(volVal))
										{
											response.status = 400; // Bad Request
										}
										else
										{
											// -144 (mute) ... 0 dB
											const int64_t volume = std::llround(std::clamp(volVal, -144., 0.) * 1000.);

											VariantValue::Key("Volume").Set(m_config, volume);
										}
									}
								}
								else
								{
									i = mapKeyValue.find("progress"s);

									if (i != mapKeyValue.end())
									{
										uint64_t progressValues[3]{};

										if (!ownsSession)
										{
											spdlog::debug("ignoring progress of {}: not the owner of the session", request.remote_addr);
											response.status = 455; // Method Not Valid in This State
										}
										else if (ParseProgress(i->second, progressValues))
										{
											uint64_t start = progressValues[0];
											uint64_t curr = progressValues[1];
											const uint64_t end = progressValues[2];

											if (end >= start)
											{
												// obviously set wrongly by some Apps (e.g. Soundcloud)
												if (start > curr)
												{
													std::swap(start, curr);
												}
												if (curr <= end)
												{
													const lock_guard<shared_mutex> guard(m_mtxDecoder);

													if (m_decoder)
													{
														const uint64_t samplingFreq = m_decoder->GetSamplingFreq();

														if (samplingFreq > 0)
														{
															m_duration = ClampToInt((end - start) / samplingFreq);
															m_position = ClampToInt((curr - start) / samplingFreq);

															m_decoder->ResetProgess();
														}
													}
												}
											}
										}
									}
								}
							}
							else if (contentType.length() > 6 && contentType.substr(0, 6) == "image/"s)
							{
								// the content is an image
								if (!ownsSession)
								{
									spdlog::debug("ignoring image of {}: not the owner of the session", request.remote_addr);
									response.status = 455; // Method Not Valid in This State
								}
								else if (m_raopEvents)
								{
									string imageType = ToUpper(contentType.substr(6));

									if (imageType == "NONE"s)
									{
										// clear current image
										m_raopEvents->OnSetCurrentImage(nullptr, 0, move(imageType));
									}
									else if (imageType == "JPEG"s || imageType == "PNG"s)
									{
										const size_t bodyLength = request.body.length();

										if (bodyLength)
										{
											// send image data to callback receiver
											m_raopEvents->OnSetCurrentImage(request.body.data(), bodyLength, move(imageType));
										}
									}
									else
									{
										spdlog::info("unknown image type: {}", imageType);
									}
								}
							}
							else
							{
								spdlog::debug("unknown content-type: {}", contentType);
							}
						}
					}
					else if (request.method == "ANNOUNCE"s)
					{
						map<string, string, httplib::detail::ci> mapKeyValue;
						string clientInfo;

						// SDP: "a=<attribute>:<value>" and "i=<session information>" lines
						ForEachLine(request.body, [&mapKeyValue, &clientInfo](string line)
							{
								Trim(line, " \t"s);

								if (line.size() < 2 || line[1] != '=')
								{
									return;
								}
								if (line[0] == 'a')
								{
									string key;
									string value;

									if (SplitKeyValue(line.substr(2), key, value))
									{
										mapKeyValue[key] = move(value);
									}
								}
								else if (line[0] == 'i' && clientInfo.empty())
								{
									clientInfo = line.substr(2);
									Trim(clientInfo, " \t"s);
								}
							});

						// an encryption key which can't be decrypted must not result in an unencrypted session
						const string rsaaeskey = mapKeyValue["rsaaeskey"s];
						const auto aesIV = Base64::Decode(mapKeyValue["aesiv"s]);
						vector<uint8_t> aesKey;

						if (!rsaaeskey.empty())
						{
							aesKey = m_rsa->Decrypt(Base64::Decode(rsaaeskey));

							if (aesKey.size() != 16 || aesIV.size() != 16)
							{
								spdlog::error("ANNOUNCE of {} with invalid encryption parameters (key: {} bytes, iv: {} bytes)",
									request.remote_addr, aesKey.size(), aesIV.size());
								response.status = 400; // Bad Request
								return;
							}
						}
						if (connectionState)
						{
							connectionState->airPlay1Session = true;
						}
						auto client = GetClient(request.remote_addr, true);

						if (!clientInfo.empty())
						{
							VariantValue::Key("clientInfo").Set(client, clientInfo);
						}
						else
						{
							VariantValue::Key("clientInfo").Set(client, MakeShared<FutureValue>(
								async(launch::async, [](const string ipAddr) -> Variant {

									return httplib::detail::IPToName(ipAddr);

									}, request.remote_addr)));
						}
						VariantValue::Key("fmtp").Set(client, mapKeyValue["fmtp"s]);
						VariantValue::Key("aesiv").Set(client, aesIV);
						VariantValue::Key("rsaaeskey").Set(client, aesKey);

						if (request.has_header("Active-Remote"s))
						{
							VariantValue::Key("Active-Remote").Set(client, request.get_header_value("Active-Remote"s));
						}
						if (request.has_header("DACP-ID"s))
						{
							VariantValue::Key("DACP-ID").Set(client, request.get_header_value("DACP-ID"s));
						}
					}
					else if (request.method == "SETUP"s)
					{
						auto client = GetClient(request.remote_addr);

						if (!client.IsValid())
						{
							// SETUP without ANNOUNCE
							response.status = 455; // Method Not Valid in This State
							return;
						}
						if (connectionState)
						{
							connectionState->airPlay1Session = true;
						}
						// what the sender is: its User-Agent ("AirPlay/770.8.1", "iTunes/12.13 (Windows; ...)")
						if (const string agent = request.get_header_value("User-Agent"s); !agent.empty())
						{
							OnSenderDetails(request.remote_addr, "AirPlay 1, "s + agent);
						}
						const string transportRequested = request.get_header_value("transport"s);

						ParseRegEx(transportRequested, "control_port=[\\d]+"s, [&](string s) -> bool
							{
								const int port = stoi(s.substr(strlen("control_port=")));

								if (port <= 65535)
								{
									VariantValue::Key("control_port").Set(client, port);
								}
								return false;
							});
						ParseRegEx(transportRequested, "timing_port=[\\d]+"s, [&](string s) -> bool
							{
								const int port = stoi(s.substr(strlen("timing_port=")));

								if (port <= 65535)
								{
									VariantValue::Key("timing_port").Set(client, port);
								}
								return false;
							});

						if (m_serviceDisabled)
						{
							response.status = 503; // Service Unavailable
							return;
						}

						if (m_raopEvents)
						{
							auto dacpID = request.get_header_value("DACP-ID"s);

							if (!dacpID.empty())
							{
								const auto activeRemote = request.get_header_value("Active-Remote"s);
								DacpID currentDacpID{ HexToInteger(dacpID), m_hostName, request.remote_addr, activeRemote, 0 };
								{
									const lock_guard<mutex> dacpGuard(m_mtxDacp);
									m_lastDacp = dacpID + "|"s + activeRemote + "|"s + request.remote_addr;
								}
								m_raopEvents->OnSetCurrentDacpID(move(currentDacpID));
							}
							else
							{
								spdlog::debug("no DACP-ID");
							}
						}
						BeginSession(request.remote_addr);

						const lock_guard<shared_mutex> guard(m_mtxDecoder);

						if (m_decoder)
						{
							m_decoder->Flush();
							StopSession(m_decoder);
							m_decoder.reset();
						}

						try
						{
							auto hairTunes = make_shared<HairTunes>(m_config, move(client));
							assert(!client.IsValid());
							m_decoder = hairTunes;

							// (its own progress comes with its metadata)
							m_duration = 0;
							m_position = 0;

							if (connectionState)
							{
								// this connection owns the session
								connectionState->airPlay1Decoder = hairTunes;

								if (request.connection)
								{
									// iTunes/iOS may send nothing on RTSP for a long time while playing (or paused):
									// keep the idle connection as long as it owns the active session
									const weak_ptr<ConnectionState> weakState = connectionState;

									request.connection->keep_idle = [this, weakState]() -> bool
									{
										const shared_lock<shared_mutex> decoderGuard(m_mtxDecoder);
										return OwnsSession(weakState.lock(), m_decoder);
									};
								}
							}
							const unsigned int serverPort = hairTunes->GetServerPort();
							const unsigned int controlPort = hairTunes->GetControlPort();
							const unsigned int timingPort = hairTunes->GetTimingPort();

							const string transportResponse =
								"RTP/AVP/UDP;unicast;mode=record;server_port="s +
								to_string(serverPort) +
								";control_port="s +
								to_string(controlPort) +
								";timing_port="s +
								to_string(timingPort);

							response.set_header("Transport"s, transportResponse);
							response.set_header("Session"s, "DEADBEEF"s);
						}
						catch (const exception& e)
						{
							spdlog::error("failed to setup decoder: {}", e.what());
							response.status = 503; // Service Unavailable

							// cleanup
							m_decoder.reset();
						}
					}
					else if (request.method == "FLUSH"s)
					{
						unsigned int flushSeq = 0;
						response.set_header("RTP-Info"s, "rtptime=0"s);

						if (request.has_header("RTP-Info"s))
						{
							const auto rtpInfo = request.get_header_value("RTP-Info"s);

							ParseRegEx(rtpInfo, "seq=\\d+"s, [&flushSeq](const string s) -> bool
								{
									flushSeq = static_cast<unsigned int>(strtoul(s.c_str() + 4, nullptr, 10));
									return false;
								});
						}
						const lock_guard<shared_mutex> guard(m_mtxDecoder);

						if (m_decoder)
						{
							if (OwnsSession(connectionState, m_decoder))
							{
								m_decoder->Flush(flushSeq);
							}
							else
							{
								spdlog::debug("ignoring FLUSH of {}: not the owner of the session", request.remote_addr);
								response.status = 455; // Method Not Valid in This State
							}
						}
					}
					else if (request.method == "TEARDOWN"s)
					{
						if (request.connection_closed_request && connectionState && !connectionState->airPlay1Session)
						{
							// a connection without an AirPlay 1 session has been closed
							// (don't affect another connection of the same client)
							return;
						}
						shared_ptr<IAudioSession> decoder;
						bool otherConnectionsSession = false;
						{
							const lock_guard<shared_mutex> guard(m_mtxDecoder);

							// only the connection which has set up the session may tear it down
							if (OwnsSession(connectionState, m_decoder))
							{
								decoder.swap(m_decoder);
							}
							else if (m_decoder && m_decoder->GetClientID() == request.remote_addr)
							{
								// the session belongs to another connection of this client (e.g. after a reconnect)
								otherConnectionsSession = true;
							}
						}
						if (!otherConnectionsSession && RemoveClient(request.remote_addr))
						{
							response.set_header("Connection"s, "close"s);
							spdlog::debug("client {} torn down", request.remote_addr);
						}
						if (decoder)
						{
							decoder->Flush();
							StopSession(decoder);
							decoder.reset();
						}

						// force a service browse
						const lock_guard<mutex> browseGuard{ browseMutex };
						browseForce = true;
						browseCondition.notify_one();
					}
					else if (request.method == "RECORD"s)
					{
						response.set_header("Audio-Latency"s, "6174"s);
					}
				}
				catch (const exception& e)
				{
					spdlog::error("exception in rtp request handler: {}", e.what());

					// otherwise httplib answers "200 OK"
					response.status = 500; // Internal Server Error
				}
				catch (...)
				{
					spdlog::error("unknown exception in rtp request handler");
					response.status = 500; // Internal Server Error
				}
			});

		spdlog::info("Starting Raop Http Server");

		int port = 5000;

		string legacyApName;
		GetValueFromRegistry(HKEY_CURRENT_USER, "ApName", legacyApName, "Software\\Shairport4w");

		if (!legacyApName.empty())
		{
			port += 10;
		}

		// try several ports until we find one to listen to
		for (; port <= 6000; ++port)
		{
			promise<bool> serverFailed;
			DnsHandlePtr airPlayServiceHandle;

			// since our http-service is blocking
			// we're publishing the Raop Service asynchronously
			const auto publishRaopService = async(launch::async, [this, &airPlayServiceHandle](future<bool>&& serverFailed, int port) 
			{
				DnsHandlePtr dnsSDHandle;
				
				// the future will timeout if the http service manages to start successfully
				if (serverFailed.wait_for(500ms) == future_status::timeout)
				{
					spdlog::info("Publishing Raop Service on Port {}", port);
					VariantValue::Key("RaopPort").Set(m_config, port);

					bool bSuccess = false;
					const bool airPlay2 = m_airPlay2->IsEnabled();
					const DnsSD::TxtRecords raopRecords = airPlay2 ? m_airPlay2->RaopTxtRecords() : DnsSD::TxtRecords{};

					try
					{
						// DnsSD will publish the service
						dnsSDHandle = m_dnsSD->CreateRaopServiceFromConfig(m_config, m_metaInfo, raopRecords);

						// check the result
						if (!dnsSDHandle->Succeeded())
						{
							// retry in case DnsSD isn't up yet
							long nTry = 10;

							do
							{
								if (serverFailed.wait_for(500ms) == future_status::ready)
								{
									return dnsSDHandle;
								}
								dnsSDHandle = m_dnsSD->CreateRaopServiceFromConfig(m_config, m_metaInfo, raopRecords);
							} while (!dnsSDHandle->Succeeded() && nTry-- > 0);
						}
						bSuccess = dnsSDHandle->Succeeded();

						if (bSuccess && airPlay2)
						{
							airPlayServiceHandle = m_dnsSD->CreateAirPlayService(m_config, m_airPlay2->AirPlayTxtRecords());

							if (airPlayServiceHandle->Succeeded())
							{
								spdlog::info("Published AirPlay 2 Service");
							}
							else
							{
								spdlog::error("*Failed* to publish AirPlay 2 Service with code {}", airPlayServiceHandle->ErrorCode());
							}
						}
						else if (!airPlay2 && VariantValue::Key("EnableAirPlay2").TryGet<bool>(m_config).value_or(false))
						{
							spdlog::warn("AirPlay 2 is enabled but not available (FFmpeg missing or password protection active)");
						}
					}
					catch(const exception& e)
					{
						spdlog::error("Exception while publishing Raop Service: {}", e.what());
					}
					if (!bSuccess)
					{
						m_errorState = GetLastError();

						if (m_errorState == ERROR_SUCCESS)
						{
							if (dnsSDHandle)
							{
								m_errorState = static_cast<uint32_t>(dnsSDHandle->ErrorCode());
							}
							if (m_errorState == ERROR_SUCCESS)
							{
								m_errorState = ERROR_EXCEPTION_IN_SERVICE;
							}
						}
					}
					else
					{
						m_errorState = ERROR_SUCCESS;
					}
					if (m_raopEvents)
					{
						// notify the event sink
						m_raopEvents->OnCreateRaopService(bSuccess);
					}
					
					if (bSuccess)
					{
						spdlog::debug("Succeeded to publish RAOP Service with name \"{}\"", VariantValue::Key("APname").Get<string>(m_config));
					}
					else
					{
						spdlog::error("*Failed* to publish RAOP Service \"{}\" with code {}",
							VariantValue::Key("APname").Get<string>(m_config), m_errorState.load());
					}
				}
				return dnsSDHandle;
			}, serverFailed.get_future(), port);

			// listen for incoming http-requests
			// blocks, in case the port can be aquired by us
			if (!m_srvHttp->listen("0.0.0.0"s, port))
			{
				// signal the async publisher, that we've failed
				serverFailed.set_value(true);
				spdlog::debug("Could not start RaopServer on port {}", port);

				// try next port in row
				continue;
			}
			serverFailed.set_value(false);
			break;
		}
		spdlog::info("Stopped RaopServer");
	}
	catch(const exception& e)
	{
		spdlog::error("Failed to start RaopServer: {}", e.what());

		if (m_raopEvents)
		{
			m_errorState = GetLastError();
			// notify the event sink
			m_raopEvents->OnCreateRaopService(false);
		}
	}

	if (browseThread.joinable())
	{
		{
			const lock_guard<mutex> guard{ browseMutex };
			browseStop = true;
			browseCondition.notify_all();
		}
		browseThread.join();
	}
	spdlog::info("Stopped Raop Browser");

	shared_ptr<IAudioSession> decoder;
	{
		const lock_guard<shared_mutex> guard(m_mtxDecoder);
		decoder.swap(m_decoder);
	}
	if (decoder)
	{
		decoder->Flush();
		StopSession(decoder);
		decoder.reset();
	}
}

// RFC 2617 digest as used by RAOP (uppercase hex digests, no qop);
// "stale" is set if the credentials are correct, but for another nonce
static bool DigestOk(const httplib::Request& request, const string& password, const string& nonce, const string& realm, bool& stale)
{
	stale = false;

	const string strAuth = request.get_header_value("Authorization"s);

	if (nonce.empty() || strAuth.size() <= 7 || CopyToLower(strAuth.substr(0, 7)) != "digest "s)
	{
		return false;
	}
	map<string, string> mapAuth;

	ParseRegEx(strAuth.substr(7), "[^\\s=]+[\\s]*=[\\s]*\"[^\"]+\""s
		, [&mapAuth](string s) -> bool
		{
			string strLeft;
			string strRight;

			if (!ParseRegEx(s, "[^\\s\"=]+"s, [&strLeft](string t) -> bool
				{
					strLeft = move(t);
					return false;
				}))
			{
				return false;
			}
			if (!ParseRegEx(s, "\"[^\"]+\""s, [&strRight](string t) -> bool
				{
					Trim(t, "\""s);
					strRight = move(t);
					return false;
				}))
			{
				return false;
			}
			mapAuth.emplace(ToLower(move(strLeft)), move(strRight));
			return true;
		});

	const string uri = mapAuth["uri"s];
	const string response = CopyToLower(mapAuth["response"s]);

	// the realm has been issued by us, the uri must be the one of this request
	if (mapAuth["realm"s] != realm || uri != request.target || response.empty())
	{
		return false;
	}
	const string strDigest1 = httplib::detail::MD5_EX(mapAuth["username"s] + ":"s + realm + ":"s + password, true);
	const string strDigest2 = httplib::detail::MD5_EX(request.method + ":"s + uri, true);

	const auto expectedResponse = [&strDigest1, &strDigest2](const string& n) -> string
	{
		return CopyToLower(httplib::detail::MD5_EX(strDigest1 + ":"s + n + ":"s + strDigest2, true));
	};

	// the response must have been calculated with the nonce we've issued on this connection
	if (ConstantTimeEquals(expectedResponse(nonce), response))
	{
		return true;
	}
	const string clientNonce = mapAuth["nonce"s];

	if (!clientNonce.empty() && clientNonce != nonce && ConstantTimeEquals(expectedResponse(clientNonce), response))
	{
		stale = true;
	}
	return false;
}

int RaopServer::SendDacpCommand(const DacpID& dacpID, const string& cmd) noexcept
{
	int result = 0;

	try
	{
		httplib::Client client(dacpID.remoteIP, SWAP16(dacpID.port));
		httplib::Headers headers;

		headers.emplace("Host"s, dacpID.hostName + ".local."s);
		headers.emplace("Active-Remote"s, dacpID.activeRemote);

		auto response = client.Get("/ctrl-int/1/"s + cmd, headers);

		if (response.error() == httplib::Error::Success)
		{
			result = response.value().status;
		}
		else
		{
			result = -1;
		}
	}
	catch (const exception& e)
	{
		spdlog::error("failed to SendDacpCommand({}): {}", cmd, e.what());
	}
	return result;
}

// Dmap Parser Callbacks
void RaopServer::on_string(void* ctx, const char*, const char* name, const char* buf, size_t len)
{
	if (name && buf && len)
	{
		assert(ctx);
		DmapInfo* dmapInfo = static_cast<DmapInfo*>(ctx);

		if (strcmp(name, "daap.songalbum") == 0)
		{
			dmapInfo->album = string(buf, len);
		}
		else if (strcmp(name, "daap.songartist") == 0)
		{
			dmapInfo->artist = string(buf, len);
		}
		else if (strcmp(name, "dmap.itemname") == 0)
		{
			dmapInfo->track = string(buf, len);
		}
	}
}