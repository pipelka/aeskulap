// SPDX-License-Identifier: GPL-2.0-or-later
// STUB (Phase 0): compiles and links, no real DICOM functionality yet.
// Owned by the dicom-core agent: implement with DCMTK 3.6 (dcmdata, dcmimgle,
// dcmjpeg/dcmjpls/dcmtkcharls codecs, DcmDir for DICOMDIR). Keep pool.hh
// frozen; DCMTK types stay behind the Impl (module-internal headers allowed).

#include "imagepool/pool.hh"

#include <utility>

namespace Aeskulap {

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
};

Instance::Instance()
    : d(new Impl)
{
}

Instance::~Instance() = default;

std::shared_ptr<Instance> Instance::loadFromFile(const std::string& path, std::string* error)
{
    (void)path;
    if (error != nullptr) {
        *error = "not implemented (rewrite stub)";
    }
    return nullptr;
}

std::shared_ptr<Instance> Instance::loadFromDataset(DcmFileFormat* dataset, std::string* error)
{
    (void)dataset;
    if (error != nullptr) {
        *error = "not implemented (rewrite stub)";
    }
    return nullptr;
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
    (void)windowLevel;
    (void)frame;
    return {};
}

// ---------------------------------------------------------------------------
// Pool
// ---------------------------------------------------------------------------

struct Pool::Impl {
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
    // STUB: codec registration happens here (DJEncoderRegistration,
    // DJDecoderRegistration, DcmRLEEncoderRegistration, DcmRLEDecoderRegistration,
    // plus JPEG-LS/JPEG2000 codecs available in DCMTK 3.6).
    d->initialized = true;
}

void Pool::close()
{
    d->initialized = false;
}

std::shared_ptr<Study> Pool::loadFile(const std::string& path, const Progress& progress)
{
    (void)path;
    (void)progress;
    return nullptr;
}

std::vector<std::shared_ptr<Study>> Pool::loadDicomDir(const std::string& path,
                                                       std::string* error,
                                                       const Progress& progress)
{
    (void)path;
    (void)progress;
    if (error != nullptr) {
        *error = "not implemented (rewrite stub)";
    }
    return {};
}

void Pool::addStudy(std::shared_ptr<Study> study)
{
    if (study == nullptr) {
        return;
    }
    d->studies.push_back(std::move(study));
    studiesChanged.emit();
}

const std::vector<std::shared_ptr<Study>>& Pool::studies() const
{
    return d->studies;
}

void Pool::removeStudy(std::size_t index)
{
    if (index < d->studies.size()) {
        d->studies.erase(d->studies.begin() + static_cast<long>(index));
        studiesChanged.emit();
    }
}

void Pool::clear()
{
    d->studies.clear();
    studiesChanged.emit();
}

}  // namespace Aeskulap
