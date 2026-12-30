// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap DICOM core: instance loading + dcmimgle rendering, codec
// registration, file/DICOMDIR loaders and the study pool.
//
// DCMTK types stay behind Instance::Impl / Pool::Impl (pool.hh keeps the
// public API DCMTK-free). Cross-translation-unit helpers for network.cc live
// in dicom-internal.hh.
//
// Replaces the old ImagePool namespace (imagepool.cpp, poolinstance.cpp,
// fileloader.cpp, dicomdirloader.cpp, dicomdir.cpp).

#include "imagepool/pool.hh"

#include "imagepool/dicom-internal.hh"

#include <dcmtk/dcmdata/dcdeftag.h>
#include <dcmtk/dcmdata/dcdatset.h>
#include <dcmtk/dcmdata/dcdicdir.h>
#include <dcmtk/dcmdata/dcdirrec.h>
#include <dcmtk/dcmdata/dcfilefo.h>
#include <dcmtk/dcmdata/dcrleerg.h>
#include <dcmtk/dcmdata/dcrledrg.h>
#include <dcmtk/dcmdata/dcmetinf.h>
#include <dcmtk/dcmdata/dcxfer.h>
#include <dcmtk/dcmdata/dcuid.h>
#include <dcmtk/dcmimgle/dcmimage.h>
#include <dcmtk/dcmimgle/diutils.h>
#include <dcmtk/dcmjpeg/djdecode.h>
#include <dcmtk/dcmjpeg/djencode.h>
#include <dcmtk/dcmjpls/djdecode.h>
#include <dcmtk/dcmjpls/djencode.h>
#include <dcmtk/oflog/oflog.h>
#include <dcmtk/ofstd/ofstd.h>
#include <dcmtk/ofstd/ofstring.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <list>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <tuple>
#include <utility>

namespace Aeskulap {

namespace {

OFLogger logger()
{
    return OFLog::getLogger("aeskulap.imagepool");
}

void logWarn(const std::string& message)
{
    logger().log(OFLogger::WARN_LOG_LEVEL, message);
}

void logError(const std::string& message)
{
    logger().log(OFLogger::ERROR_LOG_LEVEL, message);
}

// ---------------------------------------------------------------------------
// Instance <-> DcmFileFormat registry.
//
// The frozen Instance API deliberately hides the backing DcmFileFormat, but
// Network::store() needs it to C-STORE instances. pool.cc is the only
// translation unit that can see Instance::Impl, so it tracks the live
// instances here; internal::instanceFileFormat() (also defined in pool.cc)
// is the lookup point for network.cc.
// ---------------------------------------------------------------------------

std::mutex g_instanceRegistryMutex;
std::map<const Instance*, DcmFileFormat*> g_instanceRegistry;

void registryInsert(const Instance* instance, DcmFileFormat* fileFormat)
{
    std::lock_guard<std::mutex> lock(g_instanceRegistryMutex);
    g_instanceRegistry[instance] = fileFormat;
}

void registryErase(const Instance* instance)
{
    std::lock_guard<std::mutex> lock(g_instanceRegistryMutex);
    g_instanceRegistry.erase(instance);
}

// ---------------------------------------------------------------------------
// Codec-registration gate.
//
// Pool::init() registers the DCMTK codecs, Pool::close() unregisters them.
// A DicomImage must neither be constructed nor used to decode while the
// codecs it needs are gone, so render() takes g_renderMutex shared and
// bails out once g_codecsRegistered is false; close() takes it exclusively,
// which drains in-flight renders before the codec cleanup runs.
// ---------------------------------------------------------------------------

std::atomic<bool> g_codecsRegistered{false};
std::shared_mutex g_renderMutex;

// ---------------------------------------------------------------------------
// Metadata extraction helpers
// ---------------------------------------------------------------------------

std::string ofToString(const OFString& value)
{
    return std::string(value.c_str(), value.length());
}

/// Read one string tag; leaves `out` untouched when absent.
template <typename T>
void readString(DcmItem* item, const DcmTagKey& tag, T& out)
{
    OFString value;
    if (item->findAndGetOFString(tag, value).good()) {
        out = ofToString(value);
    }
}

void readInt(DcmItem* item, const DcmTagKey& tag, int& out)
{
    OFString value;
    if (item->findAndGetOFString(tag, value).good()) {
        out = static_cast<int>(strtol(value.c_str(), nullptr, 10));
    }
}

void extractInstanceInfo(DcmFileFormat* fileFormat, InstanceInfo& info, E_TransferSyntax& xfer)
{
    // Transfer syntax from the file meta header (0002,0010). In-memory
    // datasets wrapped by Network::fetch carry the negotiated syntax there.
    OFString transferSyntaxUid;
    if (fileFormat->getMetaInfo()->findAndGetOFString(DCM_TransferSyntaxUID,
                                                      transferSyntaxUid).good()) {
        xfer = DcmXfer(transferSyntaxUid.c_str()).getXfer();
        if (xfer != EXS_Unknown) {
            info.transferSyntaxUid = ofToString(transferSyntaxUid);
        }
    }

    DcmDataset* ds = fileFormat->getDataset();
    readString(ds, DCM_SOPClassUID, info.sopClassUid);
    readString(ds, DCM_SOPInstanceUID, info.sopInstanceUid);
    readString(ds, DCM_Modality, info.modality);
    readString(ds, DCM_SeriesDescription, info.seriesDescription);
    readString(ds, DCM_StationName, info.stationName);
    readString(ds, DCM_StudyDate, info.studyDate);
    readString(ds, DCM_StudyTime, info.studyTime);
    readInt(ds, DCM_SeriesNumber, info.seriesNumber);
    readInt(ds, DCM_InstanceNumber, info.instanceNumber);

    Uint16 value16 = 0;
    if (ds->findAndGetUint16(DCM_Rows, value16).good()) {
        info.rows = value16;
    }
    if (ds->findAndGetUint16(DCM_Columns, value16).good()) {
        info.columns = value16;
    }
    if (ds->findAndGetUint16(DCM_BitsAllocated, value16).good()) {
        info.bitsAllocated = value16;
    }
    if (ds->findAndGetUint16(DCM_BitsStored, value16).good()) {
        info.bitsStored = value16;
    }
    Uint16 samplesPerPixel = 1;
    if (ds->findAndGetUint16(DCM_SamplesPerPixel, samplesPerPixel).good()) {
        info.isColor = samplesPerPixel > 1;
    }
    readInt(ds, DCM_NumberOfFrames, info.frames);
    if (info.frames < 1) {
        info.frames = 1;
    }

    // Window center/width (DS, may be multi-valued; use the first).
    OFString value;
    if (ds->findAndGetOFString(DCM_WindowCenter, value, 0).good()) {
        info.windowCenter = strtod(value.c_str(), nullptr);
    }
    if (ds->findAndGetOFString(DCM_WindowWidth, value, 0).good()) {
        info.windowWidth = strtod(value.c_str(), nullptr);
    }
}

}  // namespace

namespace internal {

DcmFileFormat* instanceFileFormat(const Instance& instance)
{
    std::lock_guard<std::mutex> lock(g_instanceRegistryMutex);
    const auto it = g_instanceRegistry.find(&instance);
    return it == g_instanceRegistry.end() ? nullptr : it->second;
}

void fillStudyFromDataset(DcmItem* item, Study& study)
{
    if (item == nullptr) {
        return;
    }
    readString(item, DCM_StudyInstanceUID, study.studyInstanceUid);
    readString(item, DCM_PatientName, study.patientName);
    readString(item, DCM_PatientID, study.patientId);
    readString(item, DCM_PatientSex, study.patientSex);
    readString(item, DCM_PatientBirthDate, study.patientBirthDate);
    readString(item, DCM_StudyDate, study.studyDate);
    readString(item, DCM_StudyTime, study.studyTime);
    readString(item, DCM_StudyDescription, study.studyDescription);
    readString(item, DCM_AccessionNumber, study.accessionNumber);
    readString(item, DCM_ReferringPhysicianName, study.referringPhysicianName);
    // Multi-valued tag: keep every modality, joined (DCOM style);
    // findAndGetOFString() would silently truncate to the first value.
    OFString modalities;
    if (item->findAndGetOFStringArray(DCM_ModalitiesInStudy, modalities).good()) {
        study.modalitiesInStudy = ofToString(modalities);
    }
}

}  // namespace internal

// ---------------------------------------------------------------------------
// Study
// ---------------------------------------------------------------------------

int Study::instanceCount() const
{
    int count = 0;
    for (const auto& series : series) {
        count += static_cast<int>(series.instances.size());
    }
    return count;
}

// ---------------------------------------------------------------------------
// Instance
// ---------------------------------------------------------------------------

struct Instance::Impl {
    InstanceInfo info;
    std::string path;

    // Owns the DICOM file format. Declared before `image` so that it is
    // destroyed *last* (member destruction is reverse declaration order):
    // the DicomImage references the dataset and must not outlive it.
    std::unique_ptr<DcmFileFormat> fileformat;
    E_TransferSyntax xfer = EXS_Unknown;

    // Rendering state. render() is const but mutates the lazy renderer and
    // the cache, hence the mutable mutex (DicomImage is not thread-safe).
    mutable std::mutex mutex;
    std::unique_ptr<DicomImage> image;  // created on first render
    bool rendererFailed = false;

    // Fallback window/level derived from the image min/max when neither the
    // caller nor the dataset provides one (old aeskulap behaviour).
    double defaultCenter = 0;
    double defaultWidth = 0;
    bool defaultsComputed = false;

    // Rendered-plane cache: LRU list + index, keyed by (center, width,
    // invert, frame). Bounded by entry count *and* total bytes, so W/L
    // dragging or multiframe playback cannot grow it without limit; the
    // oldest planes are evicted first.
    using CacheKey = std::tuple<double, double, bool, int>;
    struct CacheEntry {
        CacheKey key;
        PixelBuffer buffer;
    };
    std::list<CacheEntry> cacheLru;  // front = most recently used
    std::map<CacheKey, std::list<CacheEntry>::iterator> cacheIndex;
    std::size_t cacheBytes = 0;
    static constexpr std::size_t cacheLimit = 16;
    static constexpr std::size_t cacheByteLimit = 64ull * 1024 * 1024;

    /// Look up `key`, promoting it to MRU. Returns nullptr when absent.
    PixelBuffer* cacheFind(const CacheKey& key)
    {
        const auto it = cacheIndex.find(key);
        if (it == cacheIndex.end())
            return nullptr;
        cacheLru.splice(cacheLru.begin(), cacheLru, it->second);
        return &(*it->second).buffer;
    }

    /// Store `buffer` under `key` as MRU, evicting LRU entries until both
    /// bounds hold. Returns the stored buffer (a single buffer larger than
    /// the byte budget is kept rather than evicting the cache empty).
    PixelBuffer* cachePut(const CacheKey& key, PixelBuffer buffer)
    {
        const auto existing = cacheIndex.find(key);
        if (existing != cacheIndex.end()) {
            // Defensive replacement path (render() checks the cache first,
            // so this cannot normally happen).
            cacheBytes -= existing->second->buffer.data.size();
            cacheLru.erase(existing->second);
            cacheIndex.erase(existing);
        }
        cacheLru.emplace_front(CacheEntry{key, std::move(buffer)});
        cacheIndex[key] = cacheLru.begin();
        cacheBytes += cacheLru.front().buffer.data.size();
        while (cacheLru.size() > cacheLimit ||
               (cacheBytes > cacheByteLimit && cacheLru.size() > 1)) {
            cacheBytes -= cacheLru.back().buffer.data.size();
            cacheIndex.erase(cacheLru.back().key);
            cacheLru.pop_back();
        }
        return &cacheLru.front().buffer;
    }
};

Instance::Instance()
    : d(new Impl)
{
}

Instance::~Instance()
{
    registryErase(this);
}

std::shared_ptr<Instance> Instance::loadFromFile(const std::string& path, std::string* error)
{
    auto fileFormat = std::make_unique<DcmFileFormat>();
    const OFCondition cond = fileFormat->loadFile(path.c_str());
    if (cond.bad()) {
        if (error != nullptr) {
            *error = "Cannot load '" + path + "': " + ofToString(cond.text());
        }
        return nullptr;
    }

    auto instance = std::shared_ptr<Instance>(new Instance());
    instance->d->fileformat = std::move(fileFormat);
    instance->d->path = path;
    extractInstanceInfo(instance->d->fileformat.get(), instance->d->info, instance->d->xfer);
    registryInsert(instance.get(), instance->d->fileformat.get());
    return instance;
}

std::shared_ptr<Instance> Instance::loadFromDataset(DcmFileFormat* dataset, std::string* error)
{
    if (dataset == nullptr) {
        if (error != nullptr) {
            *error = "Null DcmFileFormat";
        }
        return nullptr;
    }

    auto instance = std::shared_ptr<Instance>(new Instance());
    instance->d->fileformat.reset(dataset);  // ownership transferred
    extractInstanceInfo(dataset, instance->d->info, instance->d->xfer);
    registryInsert(instance.get(), instance->d->fileformat.get());
    return instance;
}

const InstanceInfo& Instance::info() const
{
    return d->info;
}

int Instance::frameCount() const
{
    return d->info.frames;
}

const std::string& Instance::path() const
{
    return d->path;
}

PixelBuffer Instance::render(const WindowLevel& windowLevel, int frame) const
{
    // Codec registration is a precondition for decoding (Pool::init/close):
    // the shared lock is drained by close() before it unregisters the
    // codecs, and the flag turns post-close calls into empty buffers.
    if (!g_codecsRegistered.load(std::memory_order_acquire))
        return {};
    const std::shared_lock<std::shared_mutex> renderLock(g_renderMutex);

    Impl& impl = *d;
    std::lock_guard<std::mutex> lock(impl.mutex);

    const Impl::CacheKey key{windowLevel.center, windowLevel.width, windowLevel.invert, frame};
    if (PixelBuffer* cached = impl.cacheFind(key)) {
        return *cached;
    }

    // Lazy renderer creation.
    if (impl.image == nullptr && !impl.rendererFailed) {
        if (impl.fileformat == nullptr) {
            impl.rendererFailed = true;
            return {};
        }
        impl.image.reset(new DicomImage(impl.fileformat.get(), impl.xfer));
        impl.image->setNoDisplayFunction();  // no X11/GDI display pipeline
        impl.image->hideAllOverlays();       // overlays are drawn by the viewer
        if (impl.image->getStatus() != EIS_Normal) {
            logWarn(std::string("DicomImage failed: ") +
                    DicomImage::getString(impl.image->getStatus()));
            impl.image.reset();
            impl.rendererFailed = true;
        }
    }
    if (impl.image == nullptr) {
        return {};
    }

    const unsigned long frameCount = impl.image->getFrameCount();
    if (frame < 0 || static_cast<unsigned long>(frame) >= frameCount) {
        return {};
    }

    // Determine the VOI window to apply (see the WindowLevel doc in pool.hh):
    // 1. explicit caller window/level,
    // 2. else the dataset's own WindowCenter/WindowWidth,
    // 3. else min/max-derived defaults (computed once, frame-independent).
    double center = 0;
    double width = 0;
    if (windowLevel.center != 0 || windowLevel.width > 0) {
        center = windowLevel.center;
        width = windowLevel.width > 0 ? windowLevel.width : 1;
    } else if (impl.info.windowWidth > 0) {
        center = impl.info.windowCenter;
        width = impl.info.windowWidth;
    } else {
        if (!impl.defaultsComputed) {
            impl.defaultsComputed = true;
            double min = 0;
            double max = 0;
            if (impl.image->getMinMaxValues(min, max) && max > min) {
                impl.defaultCenter = (min + max) / 2;
                impl.defaultWidth = max - min;
            }
        }
        center = impl.defaultCenter;
        width = impl.defaultWidth > 0 ? impl.defaultWidth : 1;
    }
    // NB: setWindow() implicitly disables a dataset VOI LUT; we always pass an
    // explicit window, so the three-tier fallback above stays consistent.
    impl.image->setWindow(center, width);

    PixelBuffer buffer;
    buffer.width = static_cast<int>(impl.image->getWidth());
    buffer.height = static_cast<int>(impl.image->getHeight());
    buffer.channels = impl.info.isColor ? 3 : 1;

    const unsigned long size = impl.image->getOutputDataSize(8);
    if (buffer.width <= 0 || buffer.height <= 0 || size == 0) {
        return {};
    }
    buffer.data.resize(size);
    if (!impl.image->getOutputData(buffer.data.data(), size, 8,
                                   static_cast<unsigned long>(frame))) {
        logWarn("Failed to render frame " + std::to_string(frame) +
               " of " + impl.info.sopInstanceUid);
        return {};
    }
    if (windowLevel.invert) {
        for (auto& byte : buffer.data) {
            byte = static_cast<std::uint8_t>(255 - byte);
        }
    }

    // Move the freshly rendered plane into the LRU cache and hand back a
    // copy (the public API returns PixelBuffer by value).
    return *impl.cachePut(key, std::move(buffer));
}

// ---------------------------------------------------------------------------
// Pool
// ---------------------------------------------------------------------------

struct Pool::Impl {
    /// Guards `studies`: the pool is shared between loader worker threads
    /// and the UI thread. studiesChanged is emitted *outside* this lock so
    /// handlers may call back into Pool without deadlocking.
    std::mutex mutex;
    std::vector<std::shared_ptr<Study>> studies;
    bool initialized = false;
};

Pool& Pool::instance()
{
    static Pool pool;
    return pool;
}

Pool::Pool()
    : d(new Impl)
{
}

Pool::~Pool() = default;

void Pool::init()
{
    if (d->initialized) {
        return;
    }
    // Network layer initialisation (no-op on POSIX, WSAStartup on Windows).
    OFStandard::initializeNetwork();

    // JPEG (IJG, dcmjpeg): lossless + lossy, encode and decode.
    DJEncoderRegistration::registerCodecs();
    DJDecoderRegistration::registerCodecs();
    // JPEG-LS (dcmjpls).
    DJLSEncoderRegistration::registerCodecs();
    DJLSDecoderRegistration::registerCodecs();
    // Run-length encoding (dcmdata).
    DcmRLEEncoderRegistration::registerCodecs();
    DcmRLEDecoderRegistration::registerCodecs();

    // NOTE: JPEG2000 (CharLS via the dcmtkcharls module) is deliberately not
    // registered here: Debian's libdcmtk-dev 3.6.7 ships libdcmtkcharls.so
    // but no dcmtkcharls headers, so there is nothing to compile against.
    // JPEG2000 datasets will fail to decode until that is resolved.

    // Open the render gate only once every codec above is registered.
    g_codecsRegistered.store(true, std::memory_order_release);
    d->initialized = true;
}

void Pool::close()
{
    if (!d->initialized) {
        return;
    }
    // Drain in-flight renders (exclusive lock), close the gate *before*
    // unregistering, so no DicomImage can decode while codecs go away and
    // no later render() touches them.
    const std::unique_lock<std::shared_mutex> renderLock(g_renderMutex);
    g_codecsRegistered.store(false, std::memory_order_release);
    DcmRLEDecoderRegistration::cleanup();
    DcmRLEEncoderRegistration::cleanup();
    DJLSDecoderRegistration::cleanup();
    DJLSEncoderRegistration::cleanup();
    DJDecoderRegistration::cleanup();
    DJEncoderRegistration::cleanup();
    OFStandard::shutdownNetwork();
    d->initialized = false;
}

std::shared_ptr<Study> Pool::loadFile(const std::string& path, const Progress& progress)
{
    if (progress) {
        progress(0, 1, path);
    }

    std::string error;
    const auto instance = Instance::loadFromFile(path, &error);
    if (instance == nullptr) {
        logError(error);
        if (progress) {
            progress(1, 1, error);
        }
        return nullptr;
    }

    auto study = std::make_shared<Study>();
    Series series;
    if (DcmFileFormat* fileFormat = internal::instanceFileFormat(*instance);
        fileFormat != nullptr) {
        DcmDataset* ds = fileFormat->getDataset();
        internal::fillStudyFromDataset(ds, *study);
        readString(ds, DCM_SeriesInstanceUID, series.uid);
    }
    series.modality = instance->info().modality;
    series.description = instance->info().seriesDescription;
    series.number = instance->info().seriesNumber;
    study->sourcePath = path;
    series.instances.push_back(instance);
    study->series.push_back(std::move(series));

    addStudy(study);
    if (progress) {
        progress(1, 1, std::string());
    }
    return study;
}

std::vector<std::shared_ptr<Study>> Pool::loadDicomDir(const std::string& path,
                                                       std::string* error,
                                                       const Progress& progress)
{
    // First pass: walk the directory tree (metadata only) and collect the
    // image files per study/series. Second pass: load the files.
    struct PendingSeries {
        std::string uid;
        std::string modality;
        std::string description;
        int number = 0;
        std::vector<std::string> files;
    };
    struct PendingStudy {
        Study meta;
        std::vector<PendingSeries> series;
    };

    DcmDicomDir directory(path.c_str());
    const OFCondition cond = directory.error();
    if (cond.bad()) {
        if (error != nullptr) {
            *error = "Cannot load DICOMDIR '" + path + "': " + ofToString(cond.text());
        }
        return {};
    }

    const std::filesystem::path directoryPath(path);
    const std::filesystem::path baseDir = directoryPath.parent_path();

    std::vector<PendingStudy> pending;
    DcmDirectoryRecord* patientRecord = directory.getRootRecord().nextSub(nullptr);
    for (; patientRecord != nullptr; patientRecord = directory.getRootRecord().nextSub(patientRecord)) {
        if (patientRecord->getRecordType() != ERT_Patient) {
            continue;
        }
        DcmDirectoryRecord* studyRecord = patientRecord->nextSub(nullptr);
        for (; studyRecord != nullptr; studyRecord = patientRecord->nextSub(studyRecord)) {
            if (studyRecord->getRecordType() != ERT_Study) {
                continue;
            }
            pending.emplace_back();
            PendingStudy& pendingStudy = pending.back();
            internal::fillStudyFromDataset(studyRecord, pendingStudy.meta);
            // Patient identification lives on the PATIENT record; the STUDY
            // record only carries study-level tags (readString leaves values
            // untouched when a tag is absent, so this only fills in).
            readString(patientRecord, DCM_PatientName, pendingStudy.meta.patientName);
            readString(patientRecord, DCM_PatientID, pendingStudy.meta.patientId);
            readString(patientRecord, DCM_PatientSex, pendingStudy.meta.patientSex);
            readString(patientRecord, DCM_PatientBirthDate, pendingStudy.meta.patientBirthDate);
            pendingStudy.meta.sourcePath = path;

            DcmDirectoryRecord* seriesRecord = studyRecord->nextSub(nullptr);
            for (; seriesRecord != nullptr; seriesRecord = studyRecord->nextSub(seriesRecord)) {
                if (seriesRecord->getRecordType() != ERT_Series) {
                    continue;
                }
                pendingStudy.series.emplace_back();
                PendingSeries& pendingSeries = pendingStudy.series.back();
                readString(seriesRecord, DCM_SeriesInstanceUID, pendingSeries.uid);
                readString(seriesRecord, DCM_Modality, pendingSeries.modality);
                readString(seriesRecord, DCM_SeriesDescription, pendingSeries.description);
                readInt(seriesRecord, DCM_SeriesNumber, pendingSeries.number);

                DcmDirectoryRecord* imageRecord = seriesRecord->nextSub(nullptr);
                for (; imageRecord != nullptr; imageRecord = seriesRecord->nextSub(imageRecord)) {
                    if (imageRecord->getRecordType() != ERT_Image &&
                        imageRecord->getRecordType() != ERT_StoredPrint) {
                        continue;
                    }
                    DcmElement* element = nullptr;
                    if (imageRecord->findAndGetElement(DCM_ReferencedFileID, element).bad() ||
                        element == nullptr) {
                        continue;
                    }
                    // ReferencedFileID is a multi-valued path relative to the
                    // DICOMDIR location; join the components.
                    std::string file;
                    for (size_t i = 0; i < element->getVM(); ++i) {
                        OFString component;
                        if (element->getOFString(component, i).good()) {
                            file += '/';
                            file += component.c_str();
                        }
                    }
                    if (!file.empty()) {
                        pendingSeries.files.push_back((baseDir / file.substr(1)).string());
                    }
                }
            }
        }
    }

    size_t total = 0;
    for (const auto& pendingStudy : pending) {
        for (const auto& pendingSeries : pendingStudy.series) {
            total += pendingSeries.files.size();
        }
    }

    std::vector<std::shared_ptr<Study>> result;
    size_t done = 0;
    for (auto& pendingStudy : pending) {
        auto study = std::make_shared<Study>(std::move(pendingStudy.meta));
        for (auto& pendingSeries : pendingStudy.series) {
            Series series;
            series.uid = std::move(pendingSeries.uid);
            series.modality = std::move(pendingSeries.modality);
            series.description = std::move(pendingSeries.description);
            series.number = pendingSeries.number;
            for (const std::string& file : pendingSeries.files) {
                std::string fileError;
                auto instance = Instance::loadFromFile(file, &fileError);
                if (instance == nullptr) {
                    logWarn(fileError);
                } else {
                    series.instances.push_back(std::move(instance));
                }
                if (progress) {
                    progress(static_cast<int>(++done), static_cast<int>(total), file);
                }
            }
            if (!series.instances.empty()) {
                // Deterministic display order: media order (and C-MOVE
                // arrival order) is not guaranteed to follow InstanceNumber.
                std::stable_sort(series.instances.begin(), series.instances.end(),
                                 [](const std::shared_ptr<Instance>& a,
                                    const std::shared_ptr<Instance>& b) {
                                     return a->info().instanceNumber < b->info().instanceNumber;
                                 });
                study->series.push_back(std::move(series));
            }
        }
        if (study->instanceCount() > 0) {
            result.push_back(study);
            addStudy(study);
        }
    }

    if (progress) {
        progress(static_cast<int>(done), static_cast<int>(total), std::string());
    }
    return result;
}

void Pool::addStudy(std::shared_ptr<Study> study)
{
    if (study == nullptr) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->studies.push_back(std::move(study));
    }
    // Emitted outside the lock: handlers may call back into Pool.
    studiesChanged.emit();
}

std::vector<std::shared_ptr<Study>> Pool::studies() const
{
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->studies;
}

void Pool::removeStudy(std::size_t index)
{
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        if (index < d->studies.size()) {
            d->studies.erase(d->studies.begin() + static_cast<long>(index));
            removed = true;
        }
    }
    if (removed) {
        studiesChanged.emit();
    }
}

void Pool::clear()
{
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->studies.clear();
    }
    studiesChanged.emit();
}

}  // namespace Aeskulap
