// Copyright (c) 2021 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <interfaces/init.h>
#include <ipc/capnp/context.h>
#include <ipc/capnp/init.capnp.h>
#include <ipc/capnp/init.capnp.proxy.h>
#include <ipc/capnp/protocol.h>
#include <ipc/exception.h>
#include <ipc/protocol.h>
#include <kj/async.h>
#include <logging.h>
#include <mp/proxy-io.h>
#include <mp/proxy-types.h>
#include <mp/util.h>
#include <util/threadnames.h>

#include <assert.h>
#include <errno.h>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <sys/socket.h>
#include <system_error>
#include <thread>

namespace ipc {
namespace capnp {
namespace {
void IpcLogFn(mp::LogMessage message)
{
    switch (message.level) {
    case mp::Log::Trace: LogTrace(BCLog::IPC, "%s\n", message.message); return;
    case mp::Log::Debug: LogDebug(BCLog::IPC, "%s\n", message.message); return;
    case mp::Log::Info: LogInfo("ipc: %s", message.message); return;
    case mp::Log::Warning: LogWarning("ipc: %s", message.message); return;
    case mp::Log::Error: LogError("ipc: %s", message.message); return;
    case mp::Log::Raise:
        LogError("ipc: %s", message.message);
        throw Exception(message.message);
    }
}

mp::LogOptions IpcLogOptions()
{
    mp::LogOptions options;
    options.log_fn = IpcLogFn;
    // Log IPC calls at debug level at most, not trace, so their contents are
    // never written to debug.log: Rpc.executeRpc calls can contain wallet
    // passphrases and private keys. Debug level still logs the type of each
    // call.
    options.log_level = LogAcceptCategory(BCLog::IPC, BCLog::Level::Debug) ? mp::Log::Debug : mp::Log::Info;
    return options;
}

class CapnpProtocol : public Protocol
{
public:
    ~CapnpProtocol() noexcept(true)
    {
        m_loop_ref.reset();
        if (m_loop_thread.joinable()) m_loop_thread.join();
        assert(!m_loop);
    };
    std::unique_ptr<interfaces::Init> connect(int fd, const char* exe_name) override
    {
        startLoop(exe_name);
        return mp::ConnectStream<messages::Init>(*m_loop, mp::MakeStream(*m_loop, fd));
    }
    void listen(int listen_fd, const char* exe_name, interfaces::Init& init) override
    {
        startLoop(exe_name);
        if (::listen(listen_fd, /*backlog=*/5) != 0) {
            throw std::system_error(errno, std::system_category());
        }
        mp::ListenConnections<messages::Init>(*m_loop, listen_fd, init);
    }
    void serve(int fd, const char* exe_name, interfaces::Init& init, const std::function<void()>& ready_fn = {}) override
    {
        assert(!m_loop);
        mp::CurrentThread().thread_name = mp::ThreadName(exe_name);
        m_loop.emplace(exe_name, IpcLogOptions(), &m_context);
        if (ready_fn) ready_fn();
        const auto [server, connection] = mp::ServeStream<messages::Init>(*m_loop, mp::MakeStream(*m_loop, fd), init);
        m_parent_connection = &*connection;
        m_loop->loop();
        m_loop.reset();
    }
    void disconnectIncoming() override
    {
        if (!m_loop) return;
        m_loop->sync([&] {
            m_loop->m_incoming_connections.remove_if([this](mp::Connection& connection) {
                return &connection != m_parent_connection;
            });
        });
    }
    void addCleanup(std::type_index type, void* iface, std::function<void()> cleanup) override
    {
        mp::ProxyTypeRegister::types().at(type)(iface).cleanup_fns.emplace_back(std::move(cleanup));
    }
    Context& context() override { return m_context; }
    void startLoop(const char* exe_name)
    {
        if (m_loop) return;
        std::promise<void> promise;
        m_loop_thread = std::thread([&] {
            util::ThreadRename("capnp-loop");
            m_loop.emplace(exe_name, IpcLogOptions(), &m_context);
            m_loop_ref.emplace(*m_loop);
            promise.set_value();
            m_loop->loop();
            m_loop.reset();
        });
        promise.get_future().wait();
    }
    Context m_context;
    std::thread m_loop_thread;
    std::optional<mp::EventLoop> m_loop;
    std::optional<mp::EventLoopRef> m_loop_ref;
    mp::Connection* m_parent_connection{nullptr};
};
} // namespace

std::unique_ptr<Protocol> MakeCapnpProtocol() { return std::make_unique<CapnpProtocol>(); }
} // namespace capnp
} // namespace ipc
