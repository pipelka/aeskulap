// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap DICOM core: study/series/instance model, loaders, rendering.
//
// Frozen interface (Phase 0). The public API is deliberately DCMTK-free:
// metadata is exposed as plain strings/POD types and pixels as PixelBuffer.
// DCMTK state (DcmFileFormat, dcmimgle renderers) lives behind PIMPL in the
// implementation; module-internal headers may use DCMTK types freely. The
// single exception is Instance::loadFromDataset(), which takes a
// DcmFileFormat* so Network can hand over received datasets; the type is
// only forward-declared here, so this header stays includable without
// DCMTK (callers that construct a DcmFileFormat need the DCMTK headers).
//
// Replaces the old ImagePool namespace + PoolStudy/PoolSeries/PoolInstance
// (imagepool/*.h) with equivalent functionality.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <sigc++/sigc++.h>

class DcmFileFormat;  // DCMTK type; forward-declared so the public API stays usable without DCMTK headers

namespace Aeskulap {

/// An 8-bit pixel buffer produced by the rendering pipeline.
/// channels == 1: 8-bit grayscale, row-major, data.size() == width*height.
/// channels == 3: 8-bit RGB, interleaved, data.size() == width*height*3.
struct PixelBuffer {
    int width = 0;
    int height = 0;
    int channels = 1;
    std::vector<std::uint8_t> data;

    bool empty() const { return data.empty(); }
};

/// Window/level (VOI) parameters. center == 0 && width == 0 means
/// "use the dataset's own window center/width, else dcmimgle defaults".
struct WindowLevel {
    double center = 0;
    double width = 0;
    bool invert = false;
};

/// Static metadata of one SOP instance (no pixel data).
struct InstanceInfo {
    std::string sopClassUid;
    std::string sopInstanceUid;
    std::string transferSyntaxUid;
    std::string modality;
    std::string seriesDescription;
    int seriesNumber = 0;
    int instanceNumber = 0;   ///< From the dataset; 0 = not present (sort key)
    int rows = 0;
    int columns = 0;
    int frames = 1;          ///< Number of frames; > 1 for multiframe images
    int bitsAllocated = 16;
    int bitsStored = 16;
    bool isColor = false;
    std::string stationName;   ///< StationName (0008,1010); browser "Station" column
    std::string studyDate;     ///< StudyDate (0008,0020), YYYYMMDD
    std::string studyTime;     ///< StudyTime (0008,0030), HHMMSS[.fraction]
    double windowCenter = 0; ///< From the dataset; 0 = not present
    double windowWidth = 0;
};

/// One DICOM image (SOP instance), loaded from file or received in memory.
class Instance {
public:
    /// Load a DICOM file from disk. Returns nullptr and sets *error on failure.
    static std::shared_ptr<Instance> loadFromFile(const std::string& path,
                                                  std::string* error = nullptr);

    /// Wrap an in-memory DICOM dataset (e.g. received via C-MOVE).
    /// Ownership of `dataset` is transferred to the instance.
    static std::shared_ptr<Instance> loadFromDataset(DcmFileFormat* dataset,
                                                     std::string* error = nullptr);

    const InstanceInfo& info() const;

    /// Number of frames (>= 1).
    int frameCount() const;

    /// Source file path (empty for instances received over the network).
    const std::string& path() const;

    /// Render one frame (0-based) to an 8-bit PixelBuffer, applying the
    /// given window/level via DCMTK dcmimgle. Returns an empty buffer on
    /// failure -- including after Pool::close() has unregistered the codecs.
    /// Results are cached per (window/level, frame) with an LRU bound on
    /// entry count and total bytes.
    PixelBuffer render(const WindowLevel& windowLevel, int frame = 0) const;

    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;
    ~Instance();

private:
    Instance();

    struct Impl;
    std::unique_ptr<Impl> d;
};

/// One series: metadata plus its ordered instances. Plain data so loaders
/// can populate it directly.
class Series {
public:
    Series() = default;

    std::string uid;         ///< Series Instance UID
    std::string modality;
    std::string description;
    int number = 0;
    std::vector<std::shared_ptr<Instance>> instances;
};

/// One study: patient/study metadata plus series.
class Study {
public:
    Study() = default;

    // Identifiers
    std::string studyInstanceUid;

    // Patient
    std::string patientName;
    std::string patientId;
    std::string patientSex;
    std::string patientBirthDate;  ///< YYYYMMDD

    // Study
    std::string studyDate;         ///< YYYYMMDD
    std::string studyTime;
    std::string studyDescription;
    std::string accessionNumber;
    std::string referringPhysicianName;
    std::string modalitiesInStudy; ///< Comma-separated, if present in dataset

    // Provenance
    std::string sourcePath;        ///< File/DICOMDIR it was loaded from ("" = network)
    std::string serverTitle;       ///< For network-fetched studies

    std::vector<Series> series;

    /// Total number of instances across all series.
    int instanceCount() const;
};

/// The study pool plus loading entry points (old ImagePool namespace).
///
/// Thread safety: every method may be called from any thread (the study
/// list is mutex-protected, and studies() hands out a snapshot copy).
/// studiesChanged is emitted on the thread that made the change, so signal
/// handlers that touch UI state must marshal to the main thread themselves
/// (e.g. via Glib::Dispatcher). init()/close() are start-up/shut-down
/// operations: call them once each, from one thread, with no loading or
/// rendering in flight.
class Pool {
public:
    static Pool& instance();

    /// Register DCMTK codecs (JPEG incl. lossy/lossless, RLE, ...) and the
    /// DICOM environment. Call once at startup before any loading.
    void init();

    /// Release codecs and the DICOM network layer. Call at shutdown: it
    /// blocks until any in-flight renders have finished, and later
    /// Instance::render() calls return an empty buffer instead of touching
    /// unregistered codecs.
    void close();

    /// Progress reporting during loading: (done, total, message).
    using Progress = std::function<void(int done, int total, const std::string& message)>;

    /// Load a single DICOM file as a one-study pool entry. Adds the study to
    /// the pool and returns it; returns nullptr on failure (message via
    /// progress is not guaranteed, so check for nullptr).
    std::shared_ptr<Study> loadFile(const std::string& path, const Progress& progress = {});

    /// Load a DICOMDIR: one Study per study record found. Adds all to the
    /// pool; returns them (empty vector on failure, *error set).
    std::vector<std::shared_ptr<Study>> loadDicomDir(const std::string& path,
                                                     std::string* error = nullptr,
                                                     const Progress& progress = {});

    /// Register an externally loaded study (e.g. assembled by Network::fetch).
    void addStudy(std::shared_ptr<Study> study);

    /// Snapshot of the study list. Returning a copy (rather than a
    /// reference into the pool) keeps callers safe across concurrent
    /// Pool mutations from loader threads.
    std::vector<std::shared_ptr<Study>> studies() const;

    void removeStudy(std::size_t index);

    void clear();

    /// Emitted whenever the study list changes.
    sigc::signal<void()> studiesChanged;

    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

private:
    Pool();
    ~Pool();

    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace Aeskulap
