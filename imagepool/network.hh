// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap DICOM network operations (SCU side plus the local C-MOVE
// reception listener).
//
// Frozen interface (Phase 0). All operations are asynchronous: they run on
// worker threads and invoke callbacks FROM THOSE THREADS. UI code must
// marshal results back to the main thread (e.g. via Glib::Dispatcher).
//
// Replaces the old hand-rolled ASC_*/DIMSE_* code (poolnetwork.cpp,
// poolassociation.cpp, poolfindassociation.cpp, poolmoveassociation.cpp,
// netloader.cpp, netquery.cpp). Preferred implementation: DCMTK 3.6 high
// level DcmSCU (dcmnet/scu.h) for C-ECHO/C-FIND/C-STORE/C-MOVE requests,
// with a local listener for C-MOVE reception (dcmnet DcmSCP or, as a
// fallback, the low-level ASC_*/DIMSE_* API which also survived into 3.6).

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "configuration/settings.hh"  // Server

namespace Aeskulap {

class Study;  // defined in pool.hh

/// C-FIND query parameters (study level). Empty string = wildcard.
/// Mirrors the old StudyManager query form fields.
/// NB: Server::relational (the old relational-query mode) is not
/// implemented; queries always use standard DICOM matching.
struct QueryParameters {
    std::string patientName;
    std::string patientId;
    std::string accessionNumber;
    std::string modality;
    std::string studyDescription;
    std::string studyDateFrom;  ///< YYYYMMDD, empty = unbounded
    std::string studyDateTo;
};

/// One C-FIND match (study level attributes).
struct QueryResult {
    std::string studyInstanceUid;
    std::string patientName;
    std::string patientId;
    std::string patientSex;
    std::string patientBirthDate;
    std::string studyDate;
    std::string studyTime;
    std::string studyDescription;
    std::string accessionNumber;
    std::string modalitiesInStudy;
    int numberOfInstances = 0;  ///< NumberOfStudyRelatedInstances when offered
    Server server;              ///< The server this result came from
};

class Network {
public:
    static Network& instance();

    /// C-ECHO (blocking). Intended to be called from a worker thread.
    /// Returns true on success; sets *error on failure.
    bool echo(const Server& server, std::string* error);

    /// Progress reporting: (done, total, message). May be invoked many times
    /// from worker threads; `total` may be 0 when unknown.
    using Progress = std::function<void(int done, int total, const std::string& message)>;

    /// C-FIND study query. Returns immediately; `callback` is invoked exactly
    /// once from a worker thread with the results (empty vector on error,
    /// error string set). The caller owns marshalling to the UI thread.
    void find(const Server& server, const QueryParameters& query,
              std::function<void(std::vector<QueryResult>, std::string error)> callback);

    /// Fetch a study via C-MOVE: the server pushes its instances to our local
    /// listener (Settings::localPort / localAeTitle). `progress` may fire many
    /// times from the worker thread; `callback` fires exactly once on
    /// completion with the assembled study (NOT yet added to the Pool — the
    /// caller decides) or nullptr + error.
    /// NB: fetch() calls are serialized internally — a second call's worker
    /// waits for the first to finish, because all receptions share the one
    /// local C-MOVE collector.
    void fetch(const Server& server, const QueryResult& study,
               Progress progress,
               std::function<void(std::shared_ptr<Study> study, std::string error)> callback);

    /// Push a local study to a server via C-STORE. `callback` fires exactly
    /// once from a worker thread; empty error string = success.
    /// NB: C-STORE is not atomic — on failure some instances may already
    /// have been stored. In-memory instances are sent as a deep copy, so a
    /// study that is still being viewed stays renderable and unmodified
    /// during the push.
    void store(const Server& server, const Study& study,
               Progress progress,
               std::function<void(std::string error)> callback);

    /// Start/stop the local C-MOVE reception listener bound to the settings'
    /// local AE title/port. fetch()/store() manage this automatically; it is
    /// exposed for the settings dialog (port/AE-title changes) and shutdown.
    void startListener();
    void stopListener();
    bool listenerRunning() const;

    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;

private:
    Network();
    ~Network();

    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace Aeskulap
