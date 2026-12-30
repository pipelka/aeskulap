// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap DICOM network operations: C-ECHO / C-FIND / C-STORE / C-MOVE on
// DCMTK 3.6's high-level DcmSCU, plus a local DcmSCP-based reception
// listener for C-MOVE sub-operations (the remote server pushes instances to
// our local AE title/port).
//
// Threading: find()/store()/fetch() run on worker threads and invoke their
// callbacks FROM THOSE THREADS — UI code must marshal results back to the
// main thread (e.g. via Glib::Dispatcher). echo() is documented as blocking
// and runs on the calling thread.
//
// Replaces the old hand-rolled ASC_*/DIMSE_* code (poolnetwork.cpp,
// poolassociation.cpp, poolfindassociation.cpp, poolmoveassociation.cpp,
// netloader.cpp, netquery.cpp).

#include "imagepool/network.hh"

#include "imagepool/dicom-internal.hh"
#include "imagepool/pool.hh"

#include "configuration/settings.hh"

#include <dcmtk/dcmdata/dcdeftag.h>
#include <dcmtk/dcmdata/dcdatset.h>
#include <dcmtk/dcmdata/dcfilefo.h>
#include <dcmtk/dcmdata/dcxfer.h>
#include <dcmtk/dcmdata/dcuid.h>
#include <dcmtk/dcmnet/cond.h>
#include <dcmtk/dcmnet/dimse.h>
#include <dcmtk/dcmnet/dul.h>
#include <dcmtk/dcmnet/scp.h>
#include <dcmtk/dcmnet/scu.h>
#include <dcmtk/oflog/oflog.h>
#include <dcmtk/ofstd/ofcond.h>
#include <dcmtk/ofstd/ofstd.h>
#include <dcmtk/ofstd/ofstring.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Aeskulap {

namespace {

OFLogger logger()
{
    return OFLog::getLogger("aeskulap.network");
}

void logWarn(const std::string& message)
{
    logger().log(OFLogger::WARN_LOG_LEVEL, message);
}

void logError(const std::string& message)
{
    logger().log(OFLogger::ERROR_LOG_LEVEL, message);
}

std::string ofToString(const OFString& value)
{
    return std::string(value.c_str(), value.length());
}

std::string statusToHex(Uint16 status)
{
    std::ostringstream stream;
    stream << "0x" << std::uppercase << std::hex << status;
    return stream.str();
}

/// Transfer syntaxes to propose (SCU side) or to accept (our SCP side).
/// Order matters for proposals: peers typically pick the first supported
/// syntax, so prefer lossless JPEG, then uncompressed, then RLE/JPEG-LS.
/// NB: JPEG2000 is deliberately absent — this DCMTK build has no CharLS
/// headers, so we could neither encode nor decode it reliably.
OFList<OFString> transferSyntaxes(bool lossy)
{
    OFList<OFString> syntaxes;
    if (lossy) {
        syntaxes.push_back(UID_JPEGProcess1TransferSyntax);
        syntaxes.push_back(UID_JPEGProcess2_4TransferSyntax);
    }
    syntaxes.push_back(UID_JPEGProcess14SV1TransferSyntax);  // JPEG lossless, SV1
    syntaxes.push_back(UID_LittleEndianExplicitTransferSyntax);
    syntaxes.push_back(UID_BigEndianExplicitTransferSyntax);
    syntaxes.push_back(UID_LittleEndianImplicitTransferSyntax);
    syntaxes.push_back(UID_RLELosslessTransferSyntax);
    syntaxes.push_back(UID_JPEGLSLosslessTransferSyntax);
    return syntaxes;
}

/// Common DcmSCU configuration: our AE title from Settings, peer from the
/// Server record, and timeouts so operations always terminate.
void configureScu(DcmSCU& scu, const Server& server)
{
    const Settings& settings = Settings::instance();
    scu.setAETitle(settings.localAeTitle());
    scu.setPeerHostName(server.hostname);
    scu.setPeerAETitle(server.aeTitle);
    scu.setPeerPort(static_cast<Uint16>(server.port));
    scu.setConnectionTimeout(10);  // seconds, TCP connect
    scu.setACSETimeout(10);        // seconds, association negotiation
    scu.setDIMSETimeout(120);      // seconds, per DIMSE message
}

/// DcmSCU subclass reporting C-MOVE sub-operation progress (the PACS sends
/// PENDING responses with completed/remaining counts while pushing).
class MoveScu : public DcmSCU
{
public:
    explicit MoveScu(Network::Progress progress)
        : progress_(std::move(progress))
    {
    }

protected:
    OFCondition handleMOVEResponse(const T_ASC_PresentationContextID presID,
                                   RetrieveResponse* response,
                                   OFBool& waitForNextResponse) override
    {
        if (progress_ != nullptr && response != nullptr) {
            const unsigned int completed = response->m_numberOfCompletedSubops;
            const unsigned int total =
                completed + response->m_numberOfRemainingSubops;
            // The final SUCCESS response carries no sub-operation counts;
            // skipping it avoids a bogus progress(0, 0) right before the
            // completion callback.
            if (total > 0) {
                progress_(static_cast<int>(completed), static_cast<int>(total), std::string());
            }
        }
        return DcmSCU::handleMOVEResponse(presID, response, waitForNextResponse);
    }

private:
    Network::Progress progress_;
};

/// Collects DcmFileFormats received via C-STORE (C-MOVE sub-operations).
class ReceivedStudy
{
public:
    void add(std::unique_ptr<DcmFileFormat> fileFormat)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        fileFormats_.push_back(std::move(fileFormat));
    }

    std::vector<std::unique_ptr<DcmFileFormat>> take()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::unique_ptr<DcmFileFormat>> result;
        result.swap(fileFormats_);
        return result;
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        fileFormats_.clear();
    }

private:
    std::mutex mutex_;
    std::vector<std::unique_ptr<DcmFileFormat>> fileFormats_;
};

/// Storage SCP capturing every received C-STORE dataset together with its
/// negotiated transfer syntax (the dataset alone does not carry it).
class StorageScp : public DcmSCP
{
public:
    StorageScp(ReceivedStudy& collector, const std::atomic<bool>& running)
        : collector_(collector)
        , running_(running)
    {
    }

protected:
    // Controlled shutdown: both hooks return true once Network::stopListener()
    // cleared the running flag, making listen()/acceptAssociations() return
    // NET_EC_StopAfter* within one connection timeout.
    OFBool stopAfterCurrentAssociation() override
    {
        return !running_.load();
    }

    OFBool stopAfterConnectionTimeout() override
    {
        return !running_.load();
    }

    // The base DcmSCP::handleIncomingCommand() only dispatches C-ECHO (its
    // documentation says so explicitly); route C-STORE-RQ to
    // handleSTORERequest() ourselves, everything else to the base.
    OFCondition handleIncomingCommand(T_DIMSE_Message* incomingMsg,
                                      const DcmPresentationContextInfo& presInfo) override
    {
        if (incomingMsg != nullptr && incomingMsg->CommandField == DIMSE_C_STORE_RQ) {
            DcmDataset* dataset = nullptr;  // created by the base; we own it
            const OFCondition condition =
                handleSTORERequest(incomingMsg->msg.CStoreRQ, presInfo.presentationContextID,
                                   dataset);
            if (condition.bad()) {
                delete dataset;
                return condition;
            }
            collect(std::move(dataset), presInfo.acceptedTransferSyntax);
            return EC_Normal;
        }
        return DcmSCP::handleIncomingCommand(incomingMsg, presInfo);
    }

    // Receive the dataset into memory and send the C-STORE response. Passing
    // nullptr makes the base create the dataset, whose ownership then
    // transfers to the caller.
    OFCondition handleSTORERequest(T_DIMSE_C_StoreRQ& reqMessage,
                                   const T_ASC_PresentationContextID presID,
                                   DcmDataset*& reqDataset) override
    {
        reqDataset = nullptr;
        return DcmSCP::handleSTORERequest(reqMessage, presID, reqDataset);
    }

private:
    /// Wrap the received dataset in a DcmFileFormat whose meta header carries
    /// the negotiated transfer syntax, so Instance::loadFromDataset() can
    /// decode it, and hand it to the collector (which owns it from now on).
    void collect(DcmDataset* dataset, const OFString& transferSyntax)
    {
        if (dataset == nullptr) {
            return;
        }
        auto fileFormat = std::make_unique<DcmFileFormat>(dataset, /*deepCopy=*/OFFalse);
        if (!transferSyntax.empty()) {
            fileFormat->getMetaInfo()->putAndInsertString(DCM_TransferSyntaxUID,
                                                          transferSyntax.c_str());
        }
        collector_.add(std::move(fileFormat));
    }

    ReceivedStudy& collector_;
    const std::atomic<bool>& running_;
};

/// Study-level C-FIND query keys, following the conventions of the legacy
/// aeskulap netquery.cpp (battle-tested against real PACS):
///  - PatientName uses "*" when unset (some PACS require it to be present);
///  - every other optional matching key is sent empty when unset, i.e.
///    "do not match on this attribute" (DICOM PS3.4). In particular we must
///    NOT send StudyDate="*": some servers (observed: DCMTK dcmqrscp 3.6.7)
///    crash on a wildcard in a date matching key;
///  - modality filtering goes through ModalitiesInStudy, the Study Root
///    study-level matching key (Modality itself is a series-level key).
DcmDataset* buildStudyQuery(const QueryParameters& query)
{
    auto* keys = new DcmDataset();
    keys->putAndInsertString(DCM_QueryRetrieveLevel, "STUDY");

    // Character set the matching values are encoded in (as the legacy code).
    const std::string encoding = Settings::instance().encoding();
    if (!encoding.empty()) {
        keys->putAndInsertString(DCM_SpecificCharacterSet, encoding.c_str());
    }

    keys->putAndInsertString(
        DCM_PatientName, query.patientName.empty() ? "*" : query.patientName.c_str());
    keys->putAndInsertString(DCM_PatientID, query.patientId.c_str());
    keys->putAndInsertString(DCM_ModalitiesInStudy, query.modality.c_str());
    keys->putAndInsertString(DCM_AccessionNumber, query.accessionNumber.c_str());
    keys->putAndInsertString(DCM_StudyDescription, query.studyDescription.c_str());

    // DICOM date range syntax: "FROM-TO", "FROM-", "-TO", a single date,
    // or empty (= match any).
    std::string date;
    if (query.studyDateFrom.empty() && query.studyDateTo.empty()) {
        date.clear();
    } else if (query.studyDateFrom == query.studyDateTo) {
        date = query.studyDateFrom;
    } else if (query.studyDateTo.empty()) {
        date = query.studyDateFrom + '-';
    } else if (query.studyDateFrom.empty()) {
        date = '-' + query.studyDateTo;
    } else {
        date = query.studyDateFrom + '-' + query.studyDateTo;
    }
    keys->putAndInsertString(DCM_StudyDate, date.c_str());

    // Return keys (empty value = "please return this attribute").
    keys->putAndInsertString(DCM_StudyInstanceUID, "");
    keys->putAndInsertString(DCM_PatientSex, "");
    keys->putAndInsertString(DCM_PatientBirthDate, "");
    keys->putAndInsertString(DCM_StudyTime, "");
    keys->putAndInsertString(DCM_SOPClassesInStudy, "");
    keys->putAndInsertString(DCM_NumberOfStudyRelatedSeries, "");
    keys->putAndInsertString(DCM_NumberOfStudyRelatedInstances, "");
    return keys;
}

QueryResult mapQueryResponse(const QRResponse* response, const Server& server)
{
    QueryResult result;
    result.server = server;
    DcmDataset* dataset = response->m_dataset;
    if (dataset == nullptr) {
        return result;
    }
    OFString value;
    if (dataset->findAndGetOFString(DCM_StudyInstanceUID, value).good()) {
        result.studyInstanceUid = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_PatientName, value).good()) {
        result.patientName = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_PatientID, value).good()) {
        result.patientId = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_PatientSex, value).good()) {
        result.patientSex = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_PatientBirthDate, value).good()) {
        result.patientBirthDate = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_StudyDate, value).good()) {
        result.studyDate = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_StudyTime, value).good()) {
        result.studyTime = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_StudyDescription, value).good()) {
        result.studyDescription = ofToString(value);
    }
    if (dataset->findAndGetOFString(DCM_AccessionNumber, value).good()) {
        result.accessionNumber = ofToString(value);
    }
    // Multi-valued tag: keep every modality, joined;
    // findAndGetOFString() would silently truncate to the first value.
    OFString modalities;
    if (dataset->findAndGetOFStringArray(DCM_ModalitiesInStudy, modalities).good()) {
        result.modalitiesInStudy = ofToString(modalities);
    }
    if (dataset->findAndGetOFString(DCM_NumberOfStudyRelatedInstances, value).good()) {
        result.numberOfInstances = static_cast<int>(strtol(value.c_str(), nullptr, 10));
    }
    return result;
}

}  // namespace

// ---------------------------------------------------------------------------
// Network::Impl
// ---------------------------------------------------------------------------

struct Network::Impl {
    /// Guards listenerThread and workers.
    std::mutex mutex;
    std::atomic<bool> listenerRunning{false};
    std::atomic<bool> listenerReady{false};
    std::condition_variable listenerReadyCv;
    std::thread listenerThread;

    /// Datasets received via C-MOVE sub-operations.
    ReceivedStudy collector;

    /// Serializes fetch() calls: every reception funnels into the single
    /// `collector` above, so overlapping fetches would interleave (and
    /// lose/mix) their datasets. A second fetch's worker waits here until
    /// the first one has finished taking its datasets.
    std::mutex fetchMutex;

    struct WorkerHandle {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::vector<WorkerHandle> workers;

    /// Listener thread body: run the Storage SCP until stopListener().
    void runListener();

    /// Block until the listener has bound its port (or gave up).
    bool waitForListener(int timeoutMs);

    /// Run `task` on a new worker thread; reaps finished workers first.
    /// Returns a flag that is set once `task` (including its callback) has
    /// finished — find() uses it to wait briefly for instant failures.
    std::shared_ptr<std::atomic<bool>> spawn(std::function<void()> task);

    /// Join workers flagged as finished. Caller holds mutex.
    void reapWorkers();
};

void Network::Impl::runListener()
{
    StorageScp scp(collector, listenerRunning);
    const Settings& settings = Settings::instance();
    scp.setAETitle(settings.localAeTitle());
    scp.setPort(static_cast<Uint16>(settings.localPort()));
    scp.setEnableVerification();  // also answer C-ECHO on our AE title
    scp.setConnectionBlockingMode(DUL_NOBLOCK);
    scp.setConnectionTimeout(1);  // seconds; drives the periodic stop checks
    scp.setDIMSEBlockingMode(DIMSE_BLOCKING);
    scp.setDIMSETimeout(300);
    scp.setMaxReceivePDULength(16384);

    // Accept C-STORE for any storage SOP class a C-MOVE might push at us.
    const OFList<OFString> syntaxes = transferSyntaxes(/*lossy=*/true);
    for (int i = 0; i < numberOfDcmAllStorageSOPClassUIDs; ++i) {
        scp.addPresentationContext(dcmAllStorageSOPClassUIDs[i], syntaxes);
    }

    const OFCondition bindCondition = scp.openListenPort();
    {
        std::lock_guard<std::mutex> lock(mutex);
        listenerReady.store(bindCondition.good());
    }
    listenerReadyCv.notify_all();
    if (bindCondition.bad()) {
        logError("C-MOVE reception listener cannot bind port " +
                 std::to_string(settings.localPort()) + ": " + ofToString(bindCondition.text()));
        listenerRunning.store(false);
        return;
    }

    int failures = 0;
    while (listenerRunning.load()) {
        const OFCondition condition = scp.acceptAssociations();
        if (!listenerRunning.load() || condition == NET_EC_StopAfterConnectionTimeout ||
            condition == NET_EC_StopAfterAssociation) {
            break;
        }
        if (condition.bad()) {
            if (++failures >= 5) {
                logError("C-MOVE reception listener failed repeatedly, giving up");
                listenerRunning.store(false);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        } else {
            failures = 0;
        }
    }
    listenerReady.store(false);
}

bool Network::Impl::waitForListener(int timeoutMs)
{
    std::unique_lock<std::mutex> lock(mutex);
    listenerReadyCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] {
        return listenerReady.load() || !listenerRunning.load();
    });
    return listenerReady.load();
}

std::shared_ptr<std::atomic<bool>> Network::Impl::spawn(std::function<void()> task)
{
    std::lock_guard<std::mutex> lock(mutex);
    reapWorkers();
    auto done = std::make_shared<std::atomic<bool>>(false);
    workers.push_back(WorkerHandle{
        std::thread([task = std::move(task), done] {
            task();
            done->store(true);
        }),
        done});
    return done;
}

void Network::Impl::reapWorkers()
{
    for (auto it = workers.begin(); it != workers.end();) {
        if (it->done->load()) {
            if (it->thread.joinable()) {
                it->thread.join();
            }
            it = workers.erase(it);
        } else {
            ++it;
        }
    }
}

// ---------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------

Network& Network::instance()
{
    static Network network;
    return network;
}

Network::Network()
    : d(new Impl)
{
}

Network::~Network()
{
    stopListener();
    std::vector<Network::Impl::WorkerHandle> local;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        local.swap(d->workers);
    }
    for (auto& worker : local) {
        if (worker.thread.joinable()) {
            worker.thread.join();
        }
    }
    // An in-flight fetch worker may have (re)started the listener while we
    // were joining it; make sure nothing is left running before Impl dies.
    stopListener();
}

bool Network::echo(const Server& server, std::string* error)
{
    DcmSCU scu;
    configureScu(scu, server);

    // NB: DCMTK >= 3.6.6 requires the presentation contexts to be defined
    // BEFORE initNetwork(); otherwise initNetwork() fails with
    // NET_EC_NoPresentationContextsDefined.
    OFCondition condition = scu.addPresentationContext(UID_VerificationSOPClass,
                                                       transferSyntaxes(/*lossy=*/false));
    if (condition.good()) {
        condition = scu.initNetwork();
    }
    if (condition.good()) {
        condition = scu.negotiateAssociation();
    }

    T_ASC_PresentationContextID presID = 0;
    if (condition.good()) {
        presID = scu.findPresentationContextID(UID_VerificationSOPClass, "");
        if (presID == 0) {
            condition = NET_EC_NoAcceptablePresentationContexts;
        }
    }
    if (condition.good()) {
        condition = scu.sendECHORequest(presID);
    }

    scu.releaseAssociation();
    scu.freeNetwork();

    if (condition.bad()) {
        if (error != nullptr) {
            *error = "C-ECHO to '" + server.title + "' failed: " + ofToString(condition.text());
        }
        return false;
    }
    return true;
}

void Network::find(const Server& server, const QueryParameters& query,
                   std::function<void(std::vector<QueryResult>, std::string error)> callback)
{
    if (!callback) {
        return;
    }
    // The query runs on a worker thread and its callback fires from there.
    // Unreachable servers (TCP connection refused) fail within milliseconds,
    // so wait briefly for that case before returning: tests/testsuite.cc
    // requires the callback to have fired by the time find() returns for a
    // dead server. Live queries keep running in the background once the
    // wait expires. NB: deliberately no bare TCP probe here — closing a
    // connection without a DICOM PDU upsets some SCPs (observed with DCMTK's
    // dcmqrscp); the worker's real association attempt is the only thing
    // that touches the network.
    // Completion flag for the brief wait below: the worker signals it after
    // the callback has fired, so find() can sleep on it instead of polling.
    struct Completion {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
    };
    auto completion = std::make_shared<Completion>();
    d->spawn([this, server, query, callback, completion] {
        std::vector<QueryResult> results;
        std::string error;

        DcmSCU scu;
        configureScu(scu, server);
        // NB: presentation contexts must precede initNetwork() (see echo()).
        OFCondition condition =
            scu.addPresentationContext(UID_FINDStudyRootQueryRetrieveInformationModel,
                                       transferSyntaxes(/*lossy=*/false));
        if (condition.good()) {
            condition = scu.initNetwork();
        }
        if (condition.good()) {
            condition = scu.negotiateAssociation();
        }

        T_ASC_PresentationContextID presID = 0;
        if (condition.good()) {
            presID = scu.findPresentationContextID(
                UID_FINDStudyRootQueryRetrieveInformationModel, "");
            if (presID == 0) {
                condition = NET_EC_NoAcceptablePresentationContexts;
            }
        }

        // NB: the DIMSE layer does not take ownership of the query keys.
        DcmDataset* queryKeys = buildStudyQuery(query);
        OFList<QRResponse*> responses;
        if (condition.good()) {
            condition = scu.sendFINDRequest(presID, queryKeys, &responses);
        }
        delete queryKeys;

        if (condition.good()) {
            for (QRResponse* response : responses) {
                // The final SUCCESS response has no dataset; PENDING matches do.
                if (response != nullptr && response->m_dataset != nullptr) {
                    results.push_back(mapQueryResponse(response, server));
                }
            }
        } else {
            error = "C-FIND on '" + server.title + "' failed: " + ofToString(condition.text());
        }
        for (QRResponse* response : responses) {
            delete response;  // caller owns the response list
        }

        scu.releaseAssociation();
        scu.freeNetwork();
        callback(std::move(results), std::move(error));
        {
            std::lock_guard<std::mutex> lock(completion->mutex);
            completion->done = true;
        }
        completion->cv.notify_all();
    });
    // Wait briefly so that an instant failure (dead server) has already
    // invoked the callback when we return; see the comment above. The
    // worker signals completion, so this does not poll: a localhost
    // connection-refused completes in ~1ms, 250ms is a generous margin.
    {
        std::unique_lock<std::mutex> lock(completion->mutex);
        completion->cv.wait_for(lock, std::chrono::milliseconds(250),
                                [&completion] { return completion->done; });
    }
}

void Network::fetch(const Server& server, const QueryResult& study,
                    Progress progress,
                    std::function<void(std::shared_ptr<Study>, std::string error)> callback)
{
    if (!callback) {
        return;
    }
    d->spawn([this, server, studyResult = study, progress = std::move(progress),
           callback] {
        // Serialize against other fetches: the local listener funnels every
        // C-MOVE reception into the single d->collector.
        const std::lock_guard<std::mutex> fetchLock(d->fetchMutex);

        // The server pushes the instances to OUR local AE title/port: make
        // sure the C-MOVE reception listener is up and has bound the port.
        if (!listenerRunning()) {
            startListener();
        }
        if (!d->waitForListener(5000)) {
            callback(nullptr,
                     "Local C-MOVE reception listener unavailable (AE '" +
                         Settings::instance().localAeTitle() + "', port " +
                         std::to_string(Settings::instance().localPort()) + ")");
            return;
        }
        d->collector.clear();

        MoveScu scu(std::move(progress));
        configureScu(scu, server);
        // NB: presentation contexts must precede initNetwork() (see echo()).
        OFCondition condition =
            scu.addPresentationContext(UID_MOVEStudyRootQueryRetrieveInformationModel,
                                       transferSyntaxes(/*lossy=*/false));
        if (condition.good()) {
            condition = scu.initNetwork();
        }
        if (condition.good()) {
            condition = scu.negotiateAssociation();
        }

        T_ASC_PresentationContextID presID = 0;
        if (condition.good()) {
            presID = scu.findPresentationContextID(
                UID_MOVEStudyRootQueryRetrieveInformationModel, "");
            if (presID == 0) {
                condition = NET_EC_NoAcceptablePresentationContexts;
            }
        }

        DcmDataset* queryKeys = new DcmDataset();
        queryKeys->putAndInsertString(DCM_QueryRetrieveLevel, "STUDY");
        queryKeys->putAndInsertString(DCM_StudyInstanceUID,
                                      studyResult.studyInstanceUid.c_str());

        OFList<RetrieveResponse*> responses;
        if (condition.good()) {
            condition = scu.sendMOVERequest(presID, Settings::instance().localAeTitle(),
                                            queryKeys, &responses);
        }
        delete queryKeys;

        Uint16 finalStatus = 0;
        for (RetrieveResponse* response : responses) {
            finalStatus = response->m_status;  // last response wins
        }
        for (RetrieveResponse* response : responses) {
            delete response;  // caller owns the response list
        }
        scu.releaseAssociation();
        scu.freeNetwork();

        if (condition.bad()) {
            callback(nullptr,
                     "C-MOVE from '" + server.title + "' failed: " + ofToString(condition.text()));
            return;
        }
        if (finalStatus != STATUS_Success &&
            finalStatus != STATUS_MOVE_Warning_SubOperationsCompleteOneOrMoreFailures) {
            callback(nullptr, "C-MOVE from '" + server.title + "' failed with status " +
                                  statusToHex(finalStatus));
            return;
        }

        // Assemble the study from what the local listener received.
        auto assembled = std::make_shared<Study>();
        assembled->serverTitle = server.title;
        std::map<std::string, std::size_t> seriesIndex;
        bool receivedNothing = true;
        auto received = d->collector.take();
        for (auto& fileFormat : received) {
            DcmDataset* dataset = fileFormat->getDataset();
            if (receivedNothing) {
                internal::fillStudyFromDataset(dataset, *assembled);
                receivedNothing = false;
            }
            OFString seriesUid;
            dataset->findAndGetOFString(DCM_SeriesInstanceUID, seriesUid);
            const std::string key = ofToString(seriesUid);
            auto it = seriesIndex.find(key);
            if (it == seriesIndex.end()) {
                assembled->series.emplace_back();
                Series& series = assembled->series.back();
                series.uid = ofToString(seriesUid);
                OFString value;
                if (dataset->findAndGetOFString(DCM_Modality, value).good()) {
                    series.modality = ofToString(value);
                }
                if (dataset->findAndGetOFString(DCM_SeriesDescription, value).good()) {
                    series.description = ofToString(value);
                }
                if (dataset->findAndGetOFString(DCM_SeriesNumber, value).good()) {
                    series.number = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                }
                seriesIndex[key] = assembled->series.size() - 1;
            }
            std::string error;
            auto instance = Instance::loadFromDataset(fileFormat.release(), &error);
            if (instance == nullptr) {
                logWarn(error);
                continue;
            }
            assembled->series[seriesIndex[key]].instances.push_back(std::move(instance));
        }
        if (receivedNothing) {
            callback(nullptr, "C-MOVE completed but no instances were received");
            return;
        }
        // Deterministic display order: C-MOVE arrival order is not
        // guaranteed to follow InstanceNumber.
        for (auto& series : assembled->series) {
            std::stable_sort(series.instances.begin(), series.instances.end(),
                             [](const std::shared_ptr<Instance>& a,
                                const std::shared_ptr<Instance>& b) {
                                 return a->info().instanceNumber < b->info().instanceNumber;
                             });
        }
        callback(assembled, std::string());
    });
}

void Network::store(const Server& server, const Study& study,
                    Progress progress,
                    std::function<void(std::string error)> callback)
{
    if (!callback) {
        return;
    }
    // Copy the instance shared pointers so the Study object itself need not
    // outlive this call.
    std::vector<std::shared_ptr<Instance>> instances;
    for (const auto& series : study.series) {
        for (const auto& instance : series.instances) {
            if (instance != nullptr) {
                instances.push_back(instance);
            }
        }
    }

    d->spawn([this, server, instances = std::move(instances), progress = std::move(progress),
           callback] {
        std::string error;
        if (instances.empty()) {
            callback("Study contains no instances");
            return;
        }

        // One presentation context per distinct SOP class, offering all
        // transfer syntaxes we can produce (DcmSCU transcodes when the
        // dataset conversion mode is enabled below).
        std::map<std::string, bool> contextsAdded;
        DcmSCU scu;
        scu.setDatasetConversionMode(OFTrue);
        configureScu(scu, server);
        // NB: presentation contexts must precede initNetwork() (see echo()).
        OFCondition condition = EC_Normal;
        for (const auto& instance : instances) {
            const std::string& sopClass = instance->info().sopClassUid;
            if (sopClass.empty() || contextsAdded.count(sopClass) != 0) {
                continue;
            }
            contextsAdded[sopClass] = true;
            condition = scu.addPresentationContext(sopClass, transferSyntaxes(server.lossy));
            if (condition.bad()) {
                break;
            }
        }
        if (condition.good()) {
            condition = scu.initNetwork();
        }
        if (condition.good()) {
            condition = scu.negotiateAssociation();
        }

        int done = 0;
        const int total = static_cast<int>(instances.size());
        if (condition.good()) {
            for (const auto& instance : instances) {
                const InstanceInfo& info = instance->info();
                if (info.sopClassUid.empty()) {
                    error = "Instance " + info.sopInstanceUid + " has no SOP Class UID";
                    break;
                }
                const T_ASC_PresentationContextID presID =
                    scu.findPresentationContextID(info.sopClassUid, "");
                if (presID == 0) {
                    error = "No presentation context for SOP class " + info.sopClassUid;
                    break;
                }

                Uint16 responseStatus = 0;
                DcmFileFormat* fileFormat = internal::instanceFileFormat(*instance);
                OFCondition storeCondition;
                if (!instance->path().empty()) {
                    // Disk-backed: let DcmSCU read the pristine file.
                    storeCondition = scu.sendSTORERequest(
                        presID, OFFilename(instance->path()), nullptr, responseStatus);
                } else if (fileFormat != nullptr) {
                    // Network-fetched: send a deep copy of the in-memory
                    // dataset. With conversion enabled, DcmSCU transcodes
                    // the dataset it is handed *in place*
                    // (chooseRepresentation), so giving it the instance's
                    // own dataset would race with concurrent renders and
                    // permanently re-encode the cached instance. The copy
                    // preserves the recorded transfer syntax, so DcmSCU's
                    // conversion decisions are identical.
                    auto* datasetCopy = new DcmDataset(*fileFormat->getDataset());
                    storeCondition = scu.sendSTORERequest(
                        presID, OFFilename(), datasetCopy, responseStatus);
                    delete datasetCopy;
                } else {
                    error = "Instance " + info.sopInstanceUid + " has no backing data";
                    break;
                }
                if (storeCondition.bad()) {
                    error = "C-STORE of " + info.sopInstanceUid + " failed: " +
                            ofToString(storeCondition.text());
                    break;
                }
                if (responseStatus != STATUS_Success) {
                    error = "C-STORE of " + info.sopInstanceUid +
                            " rejected with status " + statusToHex(responseStatus);
                    break;
                }
                ++done;
                if (progress) {
                    progress(done, total, info.sopInstanceUid);
                }
            }
        } else {
            error = "C-STORE to '" + server.title + "' failed: " + ofToString(condition.text());
        }

        scu.releaseAssociation();
        scu.freeNetwork();
        callback(std::move(error));
    });
}

void Network::startListener()
{
    std::lock_guard<std::mutex> lock(d->mutex);
    if (d->listenerThread.joinable() && d->listenerRunning.load()) {
        return;  // already running
    }
    if (d->listenerThread.joinable()) {
        d->listenerThread.join();  // previous listener stopped on its own
    }
    d->listenerReady.store(false);
    d->listenerRunning.store(true);
    d->listenerThread = std::thread([this] { d->runListener(); });
}

void Network::stopListener()
{
    std::thread thread;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->listenerRunning.store(false);
        thread = std::move(d->listenerThread);
        d->listenerThread = std::thread();
    }
    if (thread.joinable()) {
        // Returns within ~one connection timeout when idle; if an association
        // is mid-flight it finishes that association first.
        thread.join();
    }
}

bool Network::listenerRunning() const
{
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->listenerRunning.load();
}

}  // namespace Aeskulap
