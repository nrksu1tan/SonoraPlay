// tests for the hardening of the RTSP server against malicious clients on the LAN
// (httplib_raop.h limits, DMAP parser, Base64, crypto helpers)

// must match the definitions in lib/RaopServer.cpp (the inline httplib functions are shared)
#define CPPHTTPLIB_THREAD_POOL_COUNT 20
#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib/httplib_raop.h"

#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>
#include "base64.h"
#include "crypto.h"
#include "libutils.h"
#include "DmapParser.h"

using namespace std;
using namespace std::literals;

namespace
{
#ifdef MSG_NOSIGNAL
    constexpr int SendFlags = MSG_NOSIGNAL;
#else
    constexpr int SendFlags = 0;
#endif

    // a plain TCP client
    class RawConnection
    {
    public:
        explicit RawConnection(int port)
        {
            m_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

            if (m_sock != INVALID_SOCKET)
            {
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_port = htons(static_cast<uint16_t>(port));
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

                m_connected = ::connect(m_sock, reinterpret_cast<const sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr))) == 0;
            }
        }

        ~RawConnection()
        {
            Close();
        }

        RawConnection(const RawConnection&) = delete;
        RawConnection& operator=(const RawConnection&) = delete;

        bool Connected() const noexcept
        {
            return m_connected;
        }

        void Close() noexcept
        {
            if (m_sock != INVALID_SOCKET)
            {
                httplib::detail::close_socket(m_sock);
                m_sock = INVALID_SOCKET;
            }
        }

        bool Send(const string& data)
        {
            size_t offset = 0;

            while (offset < data.size())
            {
                const auto n = ::send(m_sock, data.data() + offset, static_cast<int>(data.size() - offset), SendFlags);

                if (n <= 0)
                {
                    return false;
                }
                offset += static_cast<size_t>(n);
            }
            return true;
        }

        // reads until the end of the response header, the connection is closed or the timeout elapsed
        string ReadResponse(chrono::milliseconds timeout = 3000ms)
        {
            string result;
            const auto deadline = chrono::steady_clock::now() + timeout;

            while (!m_closed && result.find("\r\n\r\n") == string::npos && chrono::steady_clock::now() < deadline)
            {
                ReadSome(result);
            }
            return result;
        }

        // true if the server closes the connection within the timeout
        bool WaitForClose(chrono::milliseconds timeout)
        {
            string ignored;
            const auto deadline = chrono::steady_clock::now() + timeout;

            while (!m_closed && chrono::steady_clock::now() < deadline)
            {
                ReadSome(ignored);
            }
            return m_closed;
        }

    private:
        void ReadSome(string& result)
        {
            if (httplib::detail::select_read(m_sock, 0, 50000) <= 0)
            {
                return;
            }
            char buffer[4096];
            const auto n = ::recv(m_sock, buffer, static_cast<int>(sizeof(buffer)), 0);

            if (n <= 0)
            {
                m_closed = true;
                return;
            }
            result.append(buffer, static_cast<size_t>(n));
        }

        socket_t    m_sock{ INVALID_SOCKET };
        bool        m_connected{ false };
        bool        m_closed{ false };
    };

    // RTSP like server with the RaopServer settings
    class TestServer
    {
    public:
        explicit TestServer(time_t idleTimeout, size_t maxConnectionsPerAddress = 0, size_t maxConnections = 0)
        {
            m_server.set_keep_alive_max_count((numeric_limits<size_t>::max)());
            m_server.set_keep_alive_timeout(idleTimeout);
            m_server.set_payload_max_length(1024 * 1024);
            m_server.set_max_connections(maxConnections);
            m_server.set_max_connections_per_address(maxConnectionsPerAddress);

            m_server.Get(".+", [this](const httplib::Request& request, httplib::Response& response)
                {
                    if (request.connection_closed_request)
                    {
                        ++m_closedRequests;
                        return;
                    }
                    response.version = request.version;
                    response.set_header("CSeq", request.get_header_value("CSeq"));
                    response.set_header("X-Echo", request.get_header_value("X-Test"));
                    response.set_header("X-Body-Length", to_string(request.body.size()));

                    if (request.path == "/keep" && request.connection)
                    {
                        // like an AirPlay 1 connection with an active session
                        request.connection->keep_idle = []() { return true; };
                    }
                });

            m_port = m_server.bind_to_any_port("127.0.0.1");
            m_thread = thread([this]() { m_server.listen_after_bind(); });
            m_server.wait_until_ready();
        }

        ~TestServer()
        {
            m_server.stop();

            if (m_thread.joinable())
            {
                m_thread.join();
            }
        }

        int Port() const noexcept
        {
            return m_port;
        }

        int ClosedRequests() const noexcept
        {
            return m_closedRequests;
        }

    private:
        httplib::Server m_server;
        int             m_port{ -1 };
        thread          m_thread;
        atomic_int      m_closedRequests{ 0 };
    };

    const string Options = "OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n"s;

    // true if the status line of the response has the status code
    bool IsStatus(const string& response, int status)
    {
        const auto statusLine = response.substr(0, response.find("\r\n"));
        return statusLine.find(" "s + to_string(status) + " "s) != string::npos;
    }

    string Be32(uint32_t v)
    {
        string s(4, '\0');

        s[0] = static_cast<char>(v >> 24);
        s[1] = static_cast<char>(v >> 16);
        s[2] = static_cast<char>(v >> 8);
        s[3] = static_cast<char>(v);
        return s;
    }

    string DmapField(const char* code, const string& payload)
    {
        return string(code, 4) + Be32(static_cast<uint32_t>(payload.size())) + payload;
    }

    // "depth" nested dmap.listingitem containers around "inner"
    string NestedDicts(int depth, const string& inner)
    {
        string data;
        data.reserve(static_cast<size_t>(depth) * 8 + inner.size());

        for (int i = 0; i < depth; ++i)
        {
            data += "mlit";
            data += Be32(static_cast<uint32_t>(8 * (depth - 1 - i) + inner.size()));
        }
        return data + inner;
    }

    class TestDmapParser : public DmapParser
    {
    public:
        int             dates{ 0 };
        vector<string>  strings;

    protected:
        void on_date(void*, const char*, const char*, uint32_t) override
        {
            ++dates;
        }

        void on_string(void*, const char*, const char*, const char* buf, size_t len) override
        {
            strings.emplace_back(buf, len);
        }
    };
}

TEST(NetworkHardening, IdleConnectionDoesNotBlockOthers)
{
    TestServer server(2);
    ASSERT_GT(server.Port(), 0);

    // connects, but never sends a request
    RawConnection idle(server.Port());
    ASSERT_TRUE(idle.Connected());

    RawConnection client(server.Port());
    ASSERT_TRUE(client.Connected());
    ASSERT_TRUE(client.Send(Options));
    EXPECT_TRUE(IsStatus(client.ReadResponse(), 200));

    // the idle connection is closed after the first request timeout
    EXPECT_TRUE(idle.WaitForClose(5000ms));
}

TEST(NetworkHardening, IdleTimeoutAndKeepIdle)
{
    TestServer server(1);
    ASSERT_GT(server.Port(), 0);

    RawConnection session(server.Port());
    RawConnection other(server.Port());
    ASSERT_TRUE(session.Connected());
    ASSERT_TRUE(other.Connected());

    ASSERT_TRUE(session.Send("GET /keep RTSP/1.0\r\nCSeq: 1\r\n\r\n"s));
    EXPECT_TRUE(IsStatus(session.ReadResponse(), 200));
    ASSERT_TRUE(other.Send(Options));
    EXPECT_TRUE(IsStatus(other.ReadResponse(), 200));

    this_thread::sleep_for(2500ms);

    // the connection with an "active session" is still open
    ASSERT_TRUE(session.Send("OPTIONS * RTSP/1.0\r\nCSeq: 2\r\n\r\n"s));
    EXPECT_TRUE(IsStatus(session.ReadResponse(), 200));

    // the other one has been closed after being idle
    EXPECT_TRUE(other.WaitForClose(2000ms));

    // closing a connection synthesizes a TEARDOWN
    const int closedBefore = server.ClosedRequests();
    session.Close();

    for (int i = 0; i < 100 && server.ClosedRequests() == closedBefore; ++i)
    {
        this_thread::sleep_for(20ms);
    }
    EXPECT_GT(server.ClosedRequests(), closedBefore);
}

TEST(NetworkHardening, OverlongLineIsRejected)
{
    TestServer server(5);
    ASSERT_GT(server.Port(), 0);

    RawConnection client(server.Port());
    ASSERT_TRUE(client.Connected());

    // the server stops reading at CPPHTTPLIB_LINE_MAX_LENGTH, so sending may fail
    client.Send("OPTIONS * RTSP/1.0\r\nX-Long: "s + string(100000, 'a') + "\r\n\r\n"s);
    EXPECT_TRUE(client.WaitForClose(5000ms));

    // the server is still working
    RawConnection other(server.Port());
    ASSERT_TRUE(other.Send(Options));
    EXPECT_TRUE(IsStatus(other.ReadResponse(), 200));
}

TEST(NetworkHardening, TooManyHeadersAreRejected)
{
    TestServer server(5);
    ASSERT_GT(server.Port(), 0);

    string request = "OPTIONS * RTSP/1.0\r\n"s;

    for (int i = 0; i < CPPHTTPLIB_HEADER_MAX_COUNT + 10; ++i)
    {
        request += "X-Header-"s + to_string(i) + ": x\r\n"s;
    }
    request += "\r\n"s;

    RawConnection client(server.Port());
    ASSERT_TRUE(client.Send(request));

    // the server stops reading at the limit: closing the connection with unread data may reset it
    // and discard the response
    const auto response = client.ReadResponse();
    EXPECT_TRUE(response.empty() || IsStatus(response, 400));
    EXPECT_TRUE(client.WaitForClose(2000ms));
}

TEST(NetworkHardening, RequestBodyFraming)
{
    TestServer server(5);
    ASSERT_GT(server.Port(), 0);

    // the rejected requests have no body: closing the connection with unread data may reset it
    // and discard the response
    {
        // chunked request bodies aren't supported (e.g. a chunk size of "-2" used to be accepted)
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("POST /x RTSP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n"s));
        EXPECT_TRUE(IsStatus(client.ReadResponse(), 501));
        EXPECT_TRUE(client.WaitForClose(2000ms));
    }
    {
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("POST /x RTSP/1.0\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n"s));
        EXPECT_TRUE(IsStatus(client.ReadResponse(), 400));
    }
    {
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("SET_PARAMETER / RTSP/1.0\r\nContent-Length: -1\r\n\r\n"s));
        EXPECT_TRUE(IsStatus(client.ReadResponse(), 400));
    }
    {
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("SET_PARAMETER / RTSP/1.0\r\nContent-Length: 5\r\nContent-Length: 6\r\n\r\n"s));
        EXPECT_TRUE(IsStatus(client.ReadResponse(), 400));
    }
    {
        // more than the payload limit of the server
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("SET_PARAMETER / RTSP/1.0\r\nContent-Length: 2000000\r\n\r\n"s));
        EXPECT_TRUE(IsStatus(client.ReadResponse(), 413));
    }
    {
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("SET_PARAMETER / RTSP/1.0\r\nCSeq: 2\r\nContent-Length: 5\r\n\r\nhello"s));
        const auto response = client.ReadResponse();
        EXPECT_TRUE(IsStatus(response, 200));
        EXPECT_NE(response.find("X-Body-Length: 5\r\n"), string::npos);
    }
    {
        // a request without Content-Length has no body (the server doesn't wait for the connection to be closed)
        RawConnection client(server.Port());
        ASSERT_TRUE(client.Send("POST /x RTSP/1.0\r\nCSeq: 3\r\n\r\n"s));
        const auto response = client.ReadResponse(2000ms);
        EXPECT_TRUE(IsStatus(response, 200));
        EXPECT_NE(response.find("X-Body-Length: 0\r\n"), string::npos);
    }
}

TEST(NetworkHardening, HeaderValuesAreNotPercentDecoded)
{
    TestServer server(5);
    ASSERT_GT(server.Port(), 0);

    RawConnection client(server.Port());
    ASSERT_TRUE(client.Send("OPTIONS * RTSP/1.0\r\nX-Test: a%0D%0Ab%41\r\n\r\n"s));
    const auto response = client.ReadResponse();
    EXPECT_TRUE(IsStatus(response, 200));
    EXPECT_NE(response.find("X-Echo: a%0D%0Ab%41\r\n"), string::npos);
}

TEST(NetworkHardening, ConnectionLimits)
{
    {
        TestServer server(5, 2);
        ASSERT_GT(server.Port(), 0);

        RawConnection c1(server.Port());
        RawConnection c2(server.Port());
        ASSERT_TRUE(c1.Send(Options));
        ASSERT_TRUE(c2.Send(Options));
        EXPECT_TRUE(IsStatus(c1.ReadResponse(), 200));
        EXPECT_TRUE(IsStatus(c2.ReadResponse(), 200));

        // a third connection of the same address is closed right away
        RawConnection c3(server.Port());
        EXPECT_TRUE(c3.WaitForClose(3000ms));

        // after closing one, a new connection is accepted again
        c1.Close();
        this_thread::sleep_for(300ms);

        RawConnection c4(server.Port());
        ASSERT_TRUE(c4.Send(Options));
        EXPECT_TRUE(IsStatus(c4.ReadResponse(), 200));
    }
    {
        TestServer server(5, 0, 1);
        ASSERT_GT(server.Port(), 0);

        RawConnection c1(server.Port());
        ASSERT_TRUE(c1.Send(Options));
        EXPECT_TRUE(IsStatus(c1.ReadResponse(), 200));

        RawConnection c2(server.Port());
        EXPECT_TRUE(c2.WaitForClose(3000ms));
    }
}

TEST(NetworkHardening, ParseChunkSizeAndContentLength)
{
    uint64_t len = 0;

    EXPECT_TRUE(httplib::detail::parse_chunk_size("1a\r\n", len));
    EXPECT_EQ(len, 26u);
    EXPECT_TRUE(httplib::detail::parse_chunk_size("10;ext=1\r\n", len));
    EXPECT_EQ(len, 16u);
    EXPECT_FALSE(httplib::detail::parse_chunk_size("-2\r\n", len));
    EXPECT_FALSE(httplib::detail::parse_chunk_size(" 2\r\n", len));
    EXPECT_FALSE(httplib::detail::parse_chunk_size("\r\n", len));
    EXPECT_FALSE(httplib::detail::parse_chunk_size("ffffffffffffffff\r\n", len));
    EXPECT_FALSE(httplib::detail::parse_chunk_size("1x\r\n", len));

    EXPECT_TRUE(httplib::detail::parse_content_length("0", len));
    EXPECT_EQ(len, 0u);
    EXPECT_TRUE(httplib::detail::parse_content_length("12345", len));
    EXPECT_EQ(len, 12345u);
    EXPECT_FALSE(httplib::detail::parse_content_length("", len));
    EXPECT_FALSE(httplib::detail::parse_content_length("-1", len));
    EXPECT_FALSE(httplib::detail::parse_content_length("+1", len));
    EXPECT_FALSE(httplib::detail::parse_content_length("1 ", len));
    EXPECT_FALSE(httplib::detail::parse_content_length("0x10", len));
    EXPECT_FALSE(httplib::detail::parse_content_length("18446744073709551616", len));
}

TEST(NetworkHardening, DmapParser)
{
    {
        TestDmapParser parser;
        const auto data = NestedDicts(DmapParser::max_depth, DmapField("minm", "abc"));
        EXPECT_EQ(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
        ASSERT_EQ(parser.strings.size(), 1u);
        EXPECT_EQ(parser.strings[0], "abc"s);
    }
    {
        // too deeply nested
        TestDmapParser parser;
        const auto data = NestedDicts(DmapParser::max_depth + 1, DmapField("minm", "abc"));
        EXPECT_NE(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
    }
    {
        // used to overflow the stack
        TestDmapParser parser;
        const auto data = NestedDicts(100000, DmapField("minm", "abc"));
        EXPECT_NE(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
    }
    {
        // a date field with less than 4 bytes
        TestDmapParser parser;
        const auto data = DmapField("asda", "xy");
        EXPECT_EQ(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
        EXPECT_EQ(parser.dates, 0);
    }
    {
        TestDmapParser parser;
        const auto data = DmapField("asda", "wxyz");
        EXPECT_EQ(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
        EXPECT_EQ(parser.dates, 1);
    }
    {
        // a field length beyond the end of the buffer
        TestDmapParser parser;
        const auto data = "minm"s + Be32(0xfffffff0u) + "abc"s;
        EXPECT_NE(parser.dmap_parse(nullptr, data.data(), data.size()), 0);
        EXPECT_TRUE(parser.strings.empty());
    }
}

TEST(NetworkHardening, Base64ShortInput)
{
    EXPECT_EQ(Base64::Encode({}), ""s);
    EXPECT_EQ(Base64::Encode({ 'f' }), "Zg=="s);
    EXPECT_EQ(Base64::Encode({ 'f', 'o' }), "Zm8="s);
    EXPECT_EQ(Base64::Encode({ 'f', 'o', 'o' }), "Zm9v"s);

    const vector<uint8_t> foo{ 'f', 'o', 'o' };
    EXPECT_EQ(Base64::Decode("Zm9v"s), foo);
}

TEST(NetworkHardening, CryptoHelpers)
{
    EXPECT_TRUE(ConstantTimeEquals(""s, ""s));
    EXPECT_TRUE(ConstantTimeEquals("abc"s, "abc"s));
    EXPECT_FALSE(ConstantTimeEquals("abc"s, "abd"s));
    EXPECT_FALSE(ConstantTimeEquals("abc"s, "ab"s));

    EXPECT_TRUE(Crypto::RandomBytes(0).empty());
    const auto r1 = Crypto::RandomBytes(16);
    const auto r2 = Crypto::RandomBytes(16);
    EXPECT_EQ(r1.size(), 16u);
    EXPECT_NE(r1, r2);

    Crypto::Rsa rsa;

    // an invalid key results in an empty result (an ANNOUNCE with it gets rejected)
    EXPECT_TRUE(rsa.Decrypt(vector<uint8_t>(256, 0x42)).empty());
    EXPECT_TRUE(rsa.Decrypt(vector<uint8_t>(1000, 0x42)).empty());

    // an oversized Apple-Challenge can't be signed
    EXPECT_TRUE(rsa.Sign(vector<uint8_t>(1000, 1)).empty());
    EXPECT_EQ(rsa.Sign(vector<uint8_t>(32, 1)).size(), 256u);
}
