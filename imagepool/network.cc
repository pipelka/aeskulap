// SPDX-License-Identifier: GPL-2.0-or-later
// STUB (Phase 0): compiles and links, no real DICOM network functionality.
// Owned by the dicom-core agent: implement with DCMTK 3.6 DcmSCU (+ local
// C-MOVE reception listener). Keep network.hh frozen; worker threads via
// Glib::Threads or std::thread; callbacks fire from worker threads.

#include "imagepool/network.hh"

#include <utility>

namespace Aeskulap {

struct Network::Impl {
    bool listenerRunning = false;
};

Network& Network::instance()
{
    static Network network;
    return network;
}

Network::Network()
    : d(new Impl)
{
}

Network::~Network() = default;

bool Network::echo(const Server& server, std::string* error)
{
    (void)server;
    if (error != nullptr) {
        *error = "not implemented (rewrite stub)";
    }
    return false;
}

void Network::find(const Server& server, const QueryParameters& query,
                   std::function<void(std::vector<QueryResult>, std::string error)> callback)
{
    (void)server;
    (void)query;
    callback({}, "not implemented (rewrite stub)");
}

void Network::fetch(const Server& server, const QueryResult& study,
                    Progress progress,
                    std::function<void(std::shared_ptr<Study> study, std::string error)> callback)
{
    (void)server;
    (void)study;
    (void)progress;
    callback(nullptr, "not implemented (rewrite stub)");
}

void Network::store(const Server& server, const Study& study,
                    Progress progress,
                    std::function<void(std::string error)> callback)
{
    (void)server;
    (void)study;
    (void)progress;
    callback("not implemented (rewrite stub)");
}

void Network::startListener()
{
    d->listenerRunning = true;
}

void Network::stopListener()
{
    d->listenerRunning = false;
}

bool Network::listenerRunning() const
{
    return d->listenerRunning;
}

}  // namespace Aeskulap
