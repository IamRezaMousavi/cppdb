#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cppdb/conn_manager.hpp>
#include <cppdb/driver_manager.hpp>

#include "dummy_driver.hpp"

#include <memory>

#if (defined(WIN32) || defined(_WIN32) || defined(__WIN32)) && !defined(__CYGWIN__)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
static void sleep(int seconds) {
    Sleep(1000 * seconds);
}
#else
#include <unistd.h>
#endif

TEST_CASE("CppDB driver manager") {
    std::shared_ptr<cppdb::backend::connection> c1, c2;

    cppdb::driver_manager &dm = cppdb::driver_manager::instance();
    dm.install_driver("dummy", std::make_shared<dummy::driver>());

    SUBCASE("Driver installation and connection management") {
        CHECK(dummy::drivers == 1);

        c1 = dm.connect("dummy:");

        CHECK(dummy::connections == 1);
        CHECK(dummy::drivers == 1);

        c2 = dm.connect("dummy:");

        CHECK(dummy::connections == 2);
        CHECK(dummy::drivers == 1);

        c1.reset();

        CHECK(dummy::connections == 1);

        c2.reset();

        CHECK(dummy::connections == 0);
        CHECK(dummy::drivers == 1);
    }
}

TEST_CASE("CppDB connection pooling") {
    std::shared_ptr<cppdb::backend::connection> c1, c2, c3;

    cppdb::driver_manager &dm = cppdb::driver_manager::instance();
    dm.install_driver("dummy", std::make_shared<dummy::driver>());

    cppdb::connections_manager &cm =
        cppdb::connections_manager::instance();

    SUBCASE("Connection pool lifecycle") {
        c1 = cm.open("dummy:@pool_size=2;@pool_max_idle=2");
        CHECK(dummy::connections == 1);

        c2 = cm.open("dummy:@pool_size=2;@pool_max_idle=2");
        CHECK(dummy::connections == 2);

        c3 = cm.open("dummy:@pool_size=2;@pool_max_idle=2");
        CHECK(dummy::connections == 3);

        c1.reset();
        CHECK(dummy::connections == 3);

        c2.reset();
        CHECK(dummy::connections == 3);

        c3.reset();
        CHECK(dummy::connections == 2);

        c3 = cm.open("dummy:@pool_size=2;@pool_max_idle=2");

        CHECK(dummy::connections == 2);
        CHECK(dummy::drivers == 1);

        cm.gc();

        CHECK(dummy::connections == 2);
        CHECK(dummy::drivers == 1);

        cm.gc();

        CHECK(dummy::connections == 2);
        CHECK(dummy::drivers == 1);

        sleep(3);

        CHECK(dummy::connections == 2);
        CHECK(dummy::drivers == 1);

        cm.gc();

        CHECK(dummy::connections == 1);
        CHECK(dummy::drivers == 1);

        c3.reset();

        CHECK(dummy::connections == 1);
        CHECK(dummy::drivers == 1);

        sleep(3);

        cm.gc();

        CHECK(dummy::connections == 0);
        CHECK(dummy::drivers == 1);
    }
}

TEST_CASE("CppDB statement caching") {
    std::shared_ptr<cppdb::backend::connection> c;
    std::shared_ptr<cppdb::backend::statement> s1, s2;

    cppdb::driver_manager &dm = cppdb::driver_manager::instance();
    dm.install_driver("dummy", std::make_shared<dummy::driver>());

    SUBCASE("Prepared statements disabled") {
        c = dm.connect("dummy:@use_prepared=off");

        s1 = c->prepare("test1");
        s2 = c->prepare("test2");

        CHECK(dummy::statements == 2);

        s1.reset();
        CHECK(dummy::statements == 1);

        s2.reset();
        CHECK(dummy::statements == 0);
    }

    SUBCASE("Prepared statement cache") {
        c = dm.connect("dummy:@use_prepared=on;@stmt_cache_size=3");

        s1 = c->prepare("test1");
        s1 = c->prepare("test2");
        s1 = c->prepare("test3");

        CHECK(dummy::statements == 3);

        s1 = c->prepare("test4");
        CHECK(dummy::statements == 4);

        s1 = c->prepare("test5");
        CHECK(dummy::statements == 4);

        s1.reset();

        s1 = c->prepare("test3");
        CHECK(dummy::statements == 3);

        s1.reset();
        CHECK(dummy::statements == 3);

        c->clear_cache();
        CHECK(dummy::statements == 0);

        s1 = c->prepare("test");
        s1.reset();

        s1 = c->prepare("test");
        CHECK(dummy::statements == 1);

        s1 = c->prepare("test1");
        CHECK(dummy::statements == 2);

        s2 = c->prepare("test1");
        CHECK(dummy::statements == 3);

        s1.reset();
        s2.reset();

        CHECK(dummy::statements == 2);
    }
}
