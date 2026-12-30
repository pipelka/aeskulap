// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap test suite: minimal no-framework harness. Extend per module.

#include <cstdio>
#include <string>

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

static void test_settings_defaults()
{
    auto& settings = Aeskulap::Settings::instance();
    // Defaults come from the old GConf schema (src/aeskulap.schemas).
    CHECK(settings.localAeTitle() == "AESKULAP");
    CHECK(settings.localPort() == 6000);
    CHECK(settings.encoding() == "ISO_IR 100");
    CHECK(settings.servers().empty());
    CHECK(settings.presets().empty());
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

int main()
{
    test_settings_defaults();
    test_settings_preset_lookup();
    test_pool_lifecycle();
    test_network_stub();

    if (failures == 0) {
        std::printf("all tests passed\n");
        return 0;
    }
    std::printf("%d test failure(s)\n", failures);
    return 1;
}