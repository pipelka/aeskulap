// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap test suite: minimal no-framework harness.
//
// Runs headless (no GTK) in both the normal and the -Dgtk4=false build.
// Covers the frozen module interfaces: Settings (defaults, first-run preset
// seeding, persistence round-trip, tolerant parsing), Pool (metadata
// extraction, dcmimgle rendering incl. window/level + invert) and Network
// (dead-server failure paths; C-ECHO, disk- and memory-backed C-STORE and
// the C-MOVE listener lifecycle against a spawned storescp when the DCMTK
// tools are installed -- skipped otherwise).

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <signal.h>
#include <string>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>

#include <dcmtk/dcmdata/dctk.h>

#include "configuration/settings.hh"
#include "imagepool/network.hh"
#include "imagepool/pool.hh"

static int failures = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

/// Best-effort removal of a directory's contents (test cleanup).
static void cleanup_dir(const std::string& dir)
{
    if (DIR* d = opendir(dir.c_str())) {
        while (struct dirent* e = readdir(d)) {
            if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0)
                continue;
            ::unlink((dir + "/" + e->d_name).c_str());
        }
        closedir(d);
    }
    ::rmdir(dir.c_str());
}

static void test_settings_defaults()
{
    auto& settings = Aeskulap::Settings::instance();
    // Defaults come from the old GConf schema (src/aeskulap.schemas).
    // Note: no load() here -- these are the in-memory defaults.
    CHECK(settings.localAeTitle() == "AESKULAP");
    CHECK(settings.localPort() == 6000);
    CHECK(settings.encoding() == "ISO_IR 100");
    CHECK(settings.servers().empty());
    CHECK(settings.presets().empty());
    CHECK(settings.filmstripThumbnailSize() == 192);
}

static void test_settings_preset_lookup()
{
    auto& settings = Aeskulap::Settings::instance();
    CHECK(settings.presets().empty());

    Aeskulap::WindowLevelPreset ct;
    ct.name = "CT Abdomen";
    ct.modality = "CT";
    ct.description = "abdomen routine";
    ct.center = 40;
    ct.width = 350;

    settings.addPreset(ct);

    Aeskulap::WindowLevelPreset found;
    CHECK(settings.findPreset("CT", "abdomen routine", found));
    CHECK(found.name == "CT Abdomen");
    CHECK(settings.findPreset("CT", "other description", found));  // modality match
    CHECK(found.name == "CT Abdomen");
    CHECK(!settings.findPreset("MR", "", found));  // no generic preset yet

    Aeskulap::WindowLevelPreset generic;
    generic.name = "Generic";
    generic.modality = "";
    generic.center = 32;
    generic.width = 400;
    settings.addPreset(generic);
    CHECK(settings.findPreset("MR", "", found));
    CHECK(found.name == "Generic");

    settings.removePreset(0);  // CT
    settings.removePreset(0);  // Generic
    CHECK(settings.presets().empty());
}

static void test_pool_lifecycle()
{
    auto& pool = Aeskulap::Pool::instance();
    pool.init();
    CHECK(pool.studies().empty());

    auto study = std::make_shared<Aeskulap::Study>();
    study->patientName = "Doe^John";
    pool.addStudy(study);
    CHECK(pool.studies().size() == 1);
    CHECK(pool.studies()[0]->patientName == "Doe^John");
    CHECK(pool.studies()[0]->instanceCount() == 0);

    pool.clear();
    CHECK(pool.studies().empty());
    pool.close();
}

static void test_network_stub()
{
    Aeskulap::Server server;
    server.title = "Test";
    server.hostname = "127.0.0.1";
    server.aeTitle = "TESTPACS";
    server.port = 11112;

    std::string error;
    CHECK(!Aeskulap::Network::instance().echo(server, &error));

    bool called = false;
    Aeskulap::Network::instance().find(server, Aeskulap::QueryParameters{},
                                       [&](std::vector<Aeskulap::QueryResult>, std::string) {
                                           called = true;
                                       });
    CHECK(called);
}

/// Settings persistence against an isolated XDG_CONFIG_HOME (set in main()):
/// first-run seeding, save/load round-trip and tolerant parsing. Must run
/// AFTER the tests above, because load() seeds presets into the singleton.
static void test_settings_roundtrip()
{
    auto& settings = Aeskulap::Settings::instance();

    // First run (no settings file): documented defaults + seeded CT presets
    // (parity with the old GConf backend's add_default_presets_ct()).
    settings.load();
    CHECK(settings.localAeTitle() == "AESKULAP");
    CHECK(settings.presets().size() == 6);
    bool sawAbdomen = false;
    bool sawLung = false;
    for (const auto& p : settings.presets()) {
        CHECK(p.modality == "CT");
        if (p.name == "Abdomen") {
            sawAbdomen = true;
            CHECK(p.center == 50);
            CHECK(p.width == 250);
        }
        if (p.name == "Lung") {
            sawLung = true;
            CHECK(p.center == -550);
            CHECK(p.width == 2000);
        }
    }
    CHECK(sawAbdomen);
    CHECK(sawLung);

    // Filmstrip thumbnail size: default, clamping and persistence.
    CHECK(settings.filmstripThumbnailSize() == 192);
    settings.setFilmstripThumbnailSize(10);
    CHECK(settings.filmstripThumbnailSize() ==
          Aeskulap::Settings::kMinFilmstripThumbnailSize);
    settings.setFilmstripThumbnailSize(9999);
    CHECK(settings.filmstripThumbnailSize() ==
          Aeskulap::Settings::kMaxFilmstripThumbnailSize);
    settings.setFilmstripThumbnailSize(160);

    // Mutate and persist.
    Aeskulap::Server server;
    server.title = "Local test PACS";
    server.hostname = "127.0.0.1";
    server.aeTitle = "TESTPACS";
    server.port = 11112;
    server.lossy = true;
    settings.addServer(server);
    settings.setLocalAeTitle("MYAET");
    settings.save();

    // Reload: everything persists, and the presets must NOT be re-seeded
    // (the settings file exists now).
    settings.load();
    CHECK(settings.localAeTitle() == "MYAET");
    CHECK(settings.servers().size() == 1);
    CHECK(settings.servers()[0].aeTitle == "TESTPACS");
    CHECK(settings.servers()[0].lossy);
    CHECK(settings.presets().size() == 6);
    CHECK(settings.filmstripThumbnailSize() == 160);

    // Tolerant parsing: an unparsable file keeps the defaults, no crash.
    if (std::FILE* f = std::fopen(settings.path().c_str(), "wb")) {
        std::fputs("[local\nport = abc\n", f);  // unclosed group -> parse error
        std::fclose(f);
    }
    settings.load();
    CHECK(settings.localAeTitle() == "AESKULAP");
    CHECK(settings.servers().empty());
    CHECK(settings.presets().empty());  // file exists -> no seeding
    CHECK(settings.filmstripThumbnailSize() == 192);  // unparsable -> default
}

/// Write a minimal but valid 64x64 8-bit CT instance (dataset W/L 250/50,
/// deterministic gradient) with pure DCMTK -- no external test-data
/// generator needed -- and return it as a one-study pool entry.
static std::shared_ptr<Aeskulap::Study> make_test_study(const std::string& path)
{
    DcmFileFormat fileformat;
    DcmDataset* ds = fileformat.getDataset();
    ds->putAndInsertString(DCM_SOPClassUID, "1.2.840.10008.5.1.4.1.1.2");  // CT
    ds->putAndInsertString(DCM_SOPInstanceUID, "1.2.826.0.1.3680043.8.498.1234567890.42");
    ds->putAndInsertString(DCM_StudyInstanceUID, "1.2.826.0.1.3680043.8.498.9876543210.42");
    ds->putAndInsertString(DCM_SeriesInstanceUID, "1.2.826.0.1.3680043.8.498.5555555555.42");
    ds->putAndInsertString(DCM_PatientName, "Test^Phantom");
    ds->putAndInsertString(DCM_PatientID, "TEST001");
    ds->putAndInsertString(DCM_Modality, "CT");
    ds->putAndInsertString(DCM_SeriesDescription, "Test series");
    ds->putAndInsertUint16(DCM_SeriesNumber, 1);
    ds->putAndInsertUint16(DCM_InstanceNumber, 1);
    ds->putAndInsertUint16(DCM_Rows, 64);
    ds->putAndInsertUint16(DCM_Columns, 64);
    ds->putAndInsertUint16(DCM_BitsAllocated, 8);
    ds->putAndInsertUint16(DCM_BitsStored, 8);
    ds->putAndInsertUint16(DCM_HighBit, 7);
    ds->putAndInsertUint16(DCM_PixelRepresentation, 0);
    ds->putAndInsertUint16(DCM_SamplesPerPixel, 1);
    ds->putAndInsertString(DCM_PhotometricInterpretation, "MONOCHROME2");
    ds->putAndInsertString(DCM_RescaleIntercept, "0");
    ds->putAndInsertString(DCM_RescaleSlope, "1");
    ds->putAndInsertString(DCM_WindowCenter, "50");
    ds->putAndInsertString(DCM_WindowWidth, "250");

    std::vector<std::uint8_t> pixels(64 * 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            pixels[y * 64 + x] = static_cast<std::uint8_t>((x * 4 + y * 2) & 0xFF);
    ds->putAndInsertUint8Array(DCM_PixelData, pixels.data(), pixels.size());

    // EXS_Unknown hits an EC_IllegalCall edge in DCMTK 3.6.7 for datasets
    // without an original transfer syntax; write explicit VR LE explicitly.
    const OFCondition cond =
        fileformat.saveFile(path.c_str(), EXS_LittleEndianExplicit);
    if (!cond.good()) {
        std::printf("FAIL: cannot write test DICOM %s: %s\n", path.c_str(),
                    cond.text());
        ++failures;
        return nullptr;
    }

    auto& pool = Aeskulap::Pool::instance();
    pool.init();
    return pool.loadFile(path);
}

/// Tag extraction + dcmimgle rendering on a synthetic CT instance.
static void test_pool_render_and_tags()
{
    char tmpl[] = "/tmp/aeskulap-render-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (dir == nullptr)
        return;
    const std::string file = std::string(dir) + "/ct_test.dcm";

    auto study = make_test_study(file);
    CHECK(study != nullptr);
    if (study != nullptr) {
        // Metadata extraction (frozen Study/Series/Instance fields).
        CHECK(study->patientName == "Test^Phantom");
        CHECK(study->patientId == "TEST001");
        CHECK(study->series.size() == 1);
        CHECK(study->series[0].modality == "CT");
        CHECK(study->instanceCount() == 1);
        CHECK(study->sourcePath == file);

        auto instance = study->series[0].instances[0];
        const auto& info = instance->info();
        CHECK(info.sopClassUid == "1.2.840.10008.5.1.4.1.1.2");
        CHECK(info.modality == "CT");
        CHECK(info.rows == 64);
        CHECK(info.columns == 64);
        CHECK(info.frames == 1);
        CHECK(!info.isColor);
        CHECK(info.windowCenter == 50);
        CHECK(info.windowWidth == 250);

        // Render with the dataset's own window/level.
        Aeskulap::WindowLevel datasetWl;  // center=0/width=0 -> dataset W/L
        auto img = instance->render(datasetWl);
        CHECK(img.width == 64);
        CHECK(img.height == 64);
        CHECK(img.channels == 1);
        CHECK(img.data.size() == 64 * 64);
        bool allSame = img.data.size() > 0;
        for (std::size_t i = 1; i < img.data.size(); ++i)
            if (img.data[i] != img.data[0]) {
                allSame = false;
                break;
            }
        CHECK(!allSame);  // the gradient must survive rendering

        // A different user window/level must change the pixels.
        Aeskulap::WindowLevel wideWl;
        wideWl.center = 500;
        wideWl.width = 2000;
        auto img2 = instance->render(wideWl);
        CHECK(!img2.empty());
        bool differs = img2.data.size() == img.data.size();
        for (std::size_t i = 0; differs && i < img.data.size(); ++i)
            if (img.data[i] != img2.data[i])
                differs = true;
        CHECK(differs);

        // Invert is the exact complement of the normal render (8-bit out).
        Aeskulap::WindowLevel inverted;
        inverted.invert = true;
        auto imgi = instance->render(inverted);
        CHECK(imgi.data.size() == img.data.size());
        bool complement = !imgi.data.empty();
        for (std::size_t i = 0; complement && i < img.data.size(); ++i)
            if (imgi.data[i] != static_cast<std::uint8_t>(255 - img.data[i]))
                complement = false;
        CHECK(complement);
    }

    Aeskulap::Pool::instance().clear();
    Aeskulap::Pool::instance().close();
    cleanup_dir(dir);
}

/// Number of non-dotfiles in a directory (0 when it cannot be opened).
static int count_dir_files(const std::string& dir)
{
    int count = 0;
    if (DIR* d = opendir(dir.c_str())) {
        while (struct dirent* e = readdir(d)) {
            if (e->d_name[0] != '.')
                ++count;
        }
        closedir(d);
    }
    return count;
}

/// Optional integration test: C-ECHO + C-STORE against a spawned storescp.
/// Skipped (passing) when the DCMTK tools are not installed.
static void test_network_storescp()
{
    const char* candidates[] = {"/usr/bin/storescp", "/usr/local/bin/storescp"};
    std::string tool;
    for (const char* c : candidates) {
        if (access(c, X_OK) == 0) {
            tool = c;
            break;
        }
    }
    if (tool.empty()) {
        std::printf("SKIP storescp integration test (storescp not found)\n");
        return;
    }

    // Isolated output directory for received files.
    char dirTmpl[] = "/tmp/aeskulap-storescp-XXXXXX";
    const char* dir = mkdtemp(dirTmpl);
    CHECK(dir != nullptr);
    if (dir == nullptr)
        return;
    const std::string outDir = dir;

    // Ephemeral loopback port: bind 0, read it back, release.
    int port = 0;
    int probe = socket(AF_INET, SOCK_STREAM, 0);
    if (probe >= 0) {
        sockaddr_in addr {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(probe, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            socklen_t len = sizeof(addr);
            if (getsockname(probe, reinterpret_cast<sockaddr*>(&addr), &len) == 0)
                port = ntohs(addr.sin_port);
        }
        close(probe);
    }
    CHECK(port != 0);

    // Spawn storescp (quiet: its logs go to /dev/null).
    const std::string portStr = std::to_string(port);
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execl(tool.c_str(), "storescp", "-od", outDir.c_str(), portStr.c_str(),
              static_cast<char*>(nullptr));
        _exit(127);
    }

    auto& net = Aeskulap::Network::instance();
    Aeskulap::Server server;
    server.title = "Local storescp";
    server.hostname = "127.0.0.1";
    server.aeTitle = "STORESCP";
    server.port = static_cast<unsigned int>(port);

    // Readiness + C-ECHO coverage: retry until storescp listens (a refused
    // connection fails fast, so this never touches a foreign service).
    bool up = false;
    for (int i = 0; i < 50 && !up; ++i) {
        std::string error;
        if (net.echo(server, &error))
            up = true;
        else
            usleep(100 * 1000);
    }
    CHECK(up);

    if (up) {
        // C-STORE a real (synthetic) study and verify storescp wrote it.
        char fileTmpl[] = "/tmp/aeskulap-store-XXXXXX";
        const char* fileDir = mkdtemp(fileTmpl);
        std::shared_ptr<Aeskulap::Study> study;
        if (fileDir != nullptr) {
            study = make_test_study(std::string(fileDir) + "/store_test.dcm");
        }
        CHECK(study != nullptr);

        if (study != nullptr) {
            std::mutex mutex;
            std::condition_variable cv;
            bool done = false;
            std::string error;
            net.store(server, *study, {}, [&](std::string e) {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    error = std::move(e);
                    done = true;
                }
                cv.notify_all();
            });
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait_for(lock, std::chrono::seconds(30), [&] { return done; });
            }
            CHECK(done);
            CHECK(error.empty());

            // storescp writes the received dataset into the output dir.
            bool gotFile = false;
            for (int i = 0; i < 20 && !gotFile; ++i) {
                if (DIR* d = opendir(outDir.c_str())) {
                    while (struct dirent* e = readdir(d)) {
                        if (e->d_name[0] != '.') {
                            gotFile = true;
                            break;
                        }
                    }
                    closedir(d);
                }
                if (!gotFile)
                    usleep(100 * 1000);
            }
            CHECK(gotFile);

            // Second store: an in-memory (network-fetched style) instance.
            // Covers the Instance->DcmFileFormat registry lookup and the
            // deep-copy send path (Network::store must not hand DcmSCU the
            // instance's own dataset).
            const int filesBefore = count_dir_files(outDir);
            auto* memFileFormat = new DcmFileFormat();
            if (memFileFormat->loadFile((std::string(fileDir) + "/store_test.dcm").c_str())
                    .good()) {
                // Distinct SOP Instance UID so storescp writes a new file.
                memFileFormat->getDataset()->putAndInsertString(
                    DCM_SOPInstanceUID, "1.2.826.0.1.3680043.8.498.1234567890.43");
                auto instance = Aeskulap::Instance::loadFromDataset(memFileFormat);
                CHECK(instance != nullptr);
                if (instance == nullptr) {
                    delete memFileFormat;  // ownership not transferred
                }
                if (instance != nullptr) {
                    auto memStudy = std::make_shared<Aeskulap::Study>();
                    Aeskulap::Series series;
                    series.uid = "1.2.826.0.1.3680043.8.498.5555555555.43";
                    series.modality = "CT";
                    series.instances.push_back(instance);
                    memStudy->series.push_back(std::move(series));

                    std::mutex mutex2;
                    std::condition_variable cv2;
                    bool done2 = false;
                    std::string error2;
                    net.store(server, *memStudy, {}, [&](std::string e) {
                        {
                            std::lock_guard<std::mutex> lock(mutex2);
                            error2 = std::move(e);
                            done2 = true;
                        }
                        cv2.notify_all();
                    });
                    {
                        std::unique_lock<std::mutex> lock(mutex2);
                        cv2.wait_for(lock, std::chrono::seconds(30), [&] { return done2; });
                    }
                    CHECK(done2);
                    CHECK(error2.empty());

                    bool gotSecond = false;
                    for (int i = 0; i < 20 && !gotSecond; ++i) {
                        gotSecond = count_dir_files(outDir) > filesBefore;
                        if (!gotSecond)
                            usleep(100 * 1000);
                    }
                    CHECK(gotSecond);
                }
            } else {
                delete memFileFormat;
            }
        }

        if (fileDir != nullptr) {
            cleanup_dir(fileDir);
        }
    }

    // Shut the child down.
    if (child > 0) {
        kill(child, SIGTERM);
        int status = 0;
        waitpid(child, &status, 0);
    }
    cleanup_dir(outDir);
}

/// C-MOVE reception listener lifecycle: binds the configured local port and
/// stops cleanly. Uses an ephemeral port so it cannot clash with a real AE.
static void test_network_listener()
{
    // Ephemeral loopback port: bind 0, read it back, release.
    int port = 0;
    int probe = socket(AF_INET, SOCK_STREAM, 0);
    if (probe >= 0) {
        sockaddr_in addr {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(probe, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            socklen_t len = sizeof(addr);
            if (getsockname(probe, reinterpret_cast<sockaddr*>(&addr), &len) == 0)
                port = ntohs(addr.sin_port);
        }
        close(probe);
    }
    CHECK(port != 0);
    if (port == 0)
        return;

    auto& settings = Aeskulap::Settings::instance();
    settings.setLocalPort(static_cast<unsigned int>(port));

    auto& net = Aeskulap::Network::instance();
    CHECK(!net.listenerRunning());
    net.startListener();
    CHECK(net.listenerRunning());
    // Give the listener thread time to bind (a failed bind clears the flag
    // from within runListener()); an ephemeral port must bind successfully.
    usleep(300 * 1000);
    CHECK(net.listenerRunning());
    net.stopListener();
    CHECK(!net.listenerRunning());
    net.stopListener();  // idempotent
    CHECK(!net.listenerRunning());
}

int main()
{
    // Isolate settings from the developer's real ~/.config: point
    // XDG_CONFIG_HOME at a fresh temp dir BEFORE anything calls
    // g_get_user_config_dir() (GLib caches it on first call).
    char cfgTmpl[] = "/tmp/aeskulap-test-XXXXXX";
    const char* cfgDir = mkdtemp(cfgTmpl);
    if (cfgDir != nullptr)
        setenv("XDG_CONFIG_HOME", cfgDir, 1);

    test_settings_defaults();
    test_settings_preset_lookup();
    test_pool_lifecycle();
    test_network_stub();
    test_settings_roundtrip();
    test_pool_render_and_tags();
    test_network_storescp();
    test_network_listener();

    if (cfgDir != nullptr) {
        cleanup_dir(std::string(cfgDir) + "/aeskulap");
        cleanup_dir(cfgDir);
    }

    if (failures == 0) {
        std::printf("all tests passed\n");
        return 0;
    }
    std::printf("%d test failure(s)\n", failures);
    return 1;
}