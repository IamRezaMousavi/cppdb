#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cppdb/backend.hpp>
#include <cppdb/driver_manager.hpp>
#include <cppdb/drivers/sqlite3_backend.hpp>
#include <cppdb/drivers/mysql_backend.hpp>
#include <cppdb/drivers/odbc_backend.hpp>
#include <cppdb/drivers/postgres_backend.hpp>

#include <cstdlib>
#include <iostream>
#include <ctime>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string connection_string;

struct Options {
    bool wide_api = false;
    bool pq_oid = false;
    bool supports_blob = true;
    bool supports_64bit_integer = true;
};

Options options;

const std::vector<int> data_sizes = {
	0,												// General 0 length string
	61,	  62,	63,	  64,	65,	  66,	67,			// mysql buffer size
	510,  511,	512,  513,	514,					// ODBC buffer size in wchars
	1020, 1021, 1022, 1023, 1024, 1025, 1026, 1027, // ODBC buffer size
	4094, 4095, 4096, 4097, 4098					// postgresql driver buffer size for LO
};

std::string make_data(std::size_t size, unsigned seed) {
    std::string value;
    value.reserve(size);
    std::srand(seed);
    for (std::size_t i = 0; i < size; ++i)
        value += static_cast<char>(std::rand() % 26 + 'a');
    return value;
}

std::tm make_time(int year, int month, int day, int hour, int minute, int second) {
    std::tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    value.tm_sec = second;
    std::mktime(&value);
    return value;
}

struct DatabaseFixture {
    std::shared_ptr<cppdb::backend::connection> db;
    std::shared_ptr<cppdb::backend::statement> stmt;
    std::shared_ptr<cppdb::backend::result> result;

    DatabaseFixture() : db(cppdb::driver_manager::instance().connect(connection_string)) {
		MESSAGE("Connection: ", connection_string);
		MESSAGE("Engine: ", db->engine());
		MESSAGE("Driver: ", db->driver());
	}

    void exec(const std::string& sql) {
        stmt = db->prepare(sql);
        stmt->exec();
    }

    void drop_table() {
        try { exec("DROP TABLE test"); } catch (const cppdb::cppdb_error&) {}
        stmt.reset();
        result.reset();
    }

    void create_basic_table() {
        drop_table();
        exec(db->engine() == "mssql" && options.wide_api
                 ? "CREATE TABLE test (x INTEGER NOT NULL, y NVARCHAR(1000))"
                 : "CREATE TABLE test (x INTEGER NOT NULL, y VARCHAR(1000))");
    }

    void create_data_table() {
        drop_table();
        if (db->engine() == "mssql") {
            exec("CREATE TABLE test (i BIGINT, r REAL, t DATETIME, s VARCHAR(5000), bl VARBINARY(MAX))");
        } else if (db->engine() == "mysql") {
            exec("CREATE TABLE test (i BIGINT, r REAL, t DATETIME DEFAULT NULL, s VARCHAR(5000), bl BLOB) ENGINE=InnoDB");
        } else if (db->engine() == "postgresql") {
            if (options.pq_oid) {
                exec("CREATE TABLE test (i BIGINT, r REAL, t TIMESTAMP, s VARCHAR(5000), bl OID)");
                exec("CREATE TRIGGER t_test BEFORE UPDATE OR DELETE ON test FOR EACH ROW EXECUTE PROCEDURE lo_manage(bl)");
            } else {
                exec("CREATE TABLE test (i BIGINT, r REAL, t TIMESTAMP, s VARCHAR(5000), bl BYTEA)");
            }
        } else if (db->engine() == "sqlite3") {
            exec("CREATE TABLE test (i INTEGER, r REAL, t TIMESTAMP, s VARCHAR(5000), bl BLOB)");
        } else {
            exec("CREATE TABLE test (i INTEGER, r REAL, t TIMESTAMP, s VARCHAR(5000))");
        }
    }

    void create_sequence_table() {
        drop_table();
        if (db->engine() == "sqlite3")
            exec("CREATE TABLE test (id INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, n INTEGER)");
        else if (db->engine() == "mysql")
            exec("CREATE TABLE test (id INTEGER PRIMARY KEY AUTO_INCREMENT NOT NULL, n INTEGER)");
        else if (db->engine() == "postgresql")
            exec("CREATE TABLE test (id SERIAL PRIMARY KEY NOT NULL, n INTEGER)");
        else if (db->engine() == "mssql")
            exec("CREATE TABLE test (id INTEGER IDENTITY(1,1) PRIMARY KEY NOT NULL, n INTEGER)");
    }

    void clear_table() { exec("DELETE FROM test"); }

    int scalar_int(const std::string& sql) {
        stmt = db->prepare(sql);
        result = stmt->query();
        int value = 0;
        REQUIRE(result->next());
        REQUIRE(result->fetch(0, value));
        return value;
    }

    ~DatabaseFixture() {
        result.reset();
        stmt.reset();
        try { drop_table(); } catch (...) {}
    }
};

TEST_CASE_FIXTURE(DatabaseFixture, "Basic SELECT, NULL handling and Unicode") {
    create_basic_table();

    stmt = db->prepare("SELECT * FROM test");
    result = stmt->query();
    CHECK_FALSE(result->next());

    exec("INSERT INTO test(x,y) VALUES(10,'foo?')");
    stmt = db->prepare("SELECT x,y FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    CHECK(result->cols() == 2);
    int integer = 0;
    std::string text;
    CHECK(result->fetch(0, integer));
    CHECK(integer == 10);
    CHECK(result->fetch(1, text));
    CHECK(text == "foo?");
    CHECK_FALSE(result->next());

    exec("INSERT INTO test(x,y) VALUES(20,NULL)");
    stmt = db->prepare("SELECT y FROM test WHERE x=?");
    stmt->bind(1, 20);
    result = stmt->query();
    REQUIRE(result->next());
    CHECK(result->is_null(0));
    text = "unchanged";
    CHECK_FALSE(result->fetch(0, text));
    CHECK(text == "unchanged");

    stmt = db->prepare("SELECT y FROM test WHERE x=?");
    stmt->bind(1, 10);
    result = stmt->query();
    REQUIRE(result->next());
    CHECK_FALSE(result->is_null(0));
    CHECK(result->fetch(0, text));
    CHECK(text == "foo?");

    if (db->engine() != "mssql" || options.wide_api) {
        const std::string unicode = "Pease שלום Мир ﺱﻼﻣ";
        stmt = db->prepare("INSERT INTO test(x,y) VALUES(?,?)");
        stmt->bind(1, 15);
        stmt->bind(2, unicode);
        stmt->exec();
        stmt = db->prepare("SELECT y FROM test WHERE x=15");
        result = stmt->query();
        REQUIRE(result->next());
        CHECK(result->fetch(0, text));
        CHECK(text == unicode);
    }
}

TEST_CASE_FIXTURE(DatabaseFixture, "Auto-increment sequence values") {
    create_sequence_table();
    if (db->engine() != "sqlite3" && db->engine() != "mysql" &&
        db->engine() != "postgresql" && db->engine() != "mssql") {
        MESSAGE("Sequence tests skipped for engine: " << db->engine());
        return;
    }

    stmt = db->prepare("INSERT INTO test(n) VALUES(?)");
    stmt->bind(1, 10);
    stmt->exec();
    CHECK(stmt->sequence_last("test_id_seq") == 1);
    stmt->reset();
    stmt->bind(1, 20);
    stmt->exec();
    CHECK(stmt->sequence_last("test_id_seq") == 2);
}

TEST_CASE_FIXTURE(DatabaseFixture, "NULLs, scalar types, timestamps, strings and blobs") {
    create_data_table();
    stmt = db->prepare(options.supports_blob
        ? (db->engine() == "mssql"
            ? "INSERT INTO test VALUES(?,?,?,?,CAST(? AS VARBINARY(MAX)))"
            : "INSERT INTO test VALUES(?,?,?,?,?)")
        : "INSERT INTO test(i,r,t,s) VALUES(?,?,?,?)");
    for (int i = 1; i <= (options.supports_blob ? 5 : 4); ++i)
        stmt->bind_null(i);
    stmt->exec();
    CHECK(stmt->affected() == 1);

    if (options.pq_oid) db->begin();
    stmt->reset();
    stmt->bind(1, 10);
    stmt->bind(2, 3.14);
    const std::time_t now = std::time(nullptr);
    std::tm timestamp = *std::localtime(&now);
    stmt->bind(3, timestamp);
    stmt->bind(4, "'to be' \\'or not' to be");
    std::istringstream blob(std::string("\xFF\0\xFE\1\2", 5));
    if (options.supports_blob) stmt->bind(5, blob);
    stmt->exec();
    if (options.pq_oid) { db->commit(); db->begin(); }

    stmt = db->prepare(options.supports_blob
        ? "SELECT i,r,t,s,bl FROM test"
        : "SELECT i,r,t,s FROM test");
    result = stmt->query();
    CHECK(result->cols() == (options.supports_blob ? 5 : 4));
    CHECK(result->column_to_name(0) == "i");
    CHECK(result->column_to_name(1) == "r");
    CHECK(result->column_to_name(2) == "t");
    CHECK(result->column_to_name(3) == "s");
    if (options.supports_blob) CHECK(result->column_to_name(4) == "bl");
    CHECK(result->name_to_column("i") == 0);
    CHECK(result->name_to_column("s") == 3);
    CHECK(result->name_to_column("x") == -1);

    REQUIRE(result->next());
    std::ostringstream fetched_blob;
    int integer = -1;
    double real = -1;
    std::tm fetched_time = {};
    std::string text = "default";
    for (int i = 0; i < result->cols(); ++i) CHECK(result->is_null(i));
    CHECK_FALSE(result->fetch(0, integer));
    CHECK_FALSE(result->fetch(1, real));
    CHECK_FALSE(result->fetch(2, fetched_time));
    CHECK_FALSE(result->fetch(3, text));
    if (options.supports_blob) CHECK_FALSE(result->fetch(4, fetched_blob));
    CHECK(integer == -1);
    CHECK(real == -1);
    CHECK(fetched_time.tm_year == 0);
    CHECK(text == "default");
    CHECK(fetched_blob.str().empty());

    REQUIRE(result->next());
    CHECK(result->fetch(0, integer));
    CHECK(result->fetch(1, real));
    CHECK(result->fetch(2, fetched_time));
    CHECK(result->fetch(3, text));
    if (options.supports_blob) CHECK(result->fetch(4, fetched_blob));
    CHECK(integer == 10);
    CHECK((real >= 3.1399 && real <= 3.1401));
    CHECK(std::mktime(&fetched_time) == now);
    CHECK(text == "'to be' \\'or not' to be");
    if (options.supports_blob) CHECK(fetched_blob.str() == std::string("\xFF\0\xFE\1\2", 5));
    CHECK_FALSE(result->next());
    result.reset();
    if (options.pq_oid) db->commit();
    clear_table();
    CHECK(stmt->affected() == 2);
}

TEST_CASE_FIXTURE(DatabaseFixture, "Transaction commit and rollback") {
    create_data_table();
    db->begin();
    exec("INSERT INTO test(i) VALUES(10)");
    exec("INSERT INTO test(i) VALUES(20)");
    db->commit();
    CHECK(scalar_int("SELECT COUNT(*) FROM test") == 2);

    clear_table();
    db->begin();
    exec("INSERT INTO test(i) VALUES(10)");
    exec("INSERT INTO test(i) VALUES(20)");
    db->rollback();
    CHECK(scalar_int("SELECT COUNT(*) FROM test") == 0);
}

TEST_CASE_FIXTURE(DatabaseFixture, "Variable-length text round trip") {
    create_data_table();
    db->begin();
    stmt = db->prepare("INSERT INTO test(i,s) VALUES(?,?)");
    for (std::size_t i = 0; i < data_sizes.size(); ++i) {
        const int size = data_sizes[i];
        const std::string value = make_data(size, static_cast<unsigned>(i));
        stmt->bind(1, size);
        stmt->bind(2, value);
        stmt->exec();
        stmt->reset();
    }
    db->commit();

    stmt = db->prepare("SELECT s FROM test WHERE i=?");
    for (std::size_t i = 0; i < data_sizes.size(); ++i) {
        const int size = data_sizes[i];
        stmt->bind(1, size);
        result = stmt->query();
        REQUIRE(result->next());
        std::string actual;
        REQUIRE(result->fetch(0, actual));
        CHECK(actual == make_data(size, static_cast<unsigned>(i)));
        result.reset();
        stmt->reset();
    }
}

TEST_CASE_FIXTURE(DatabaseFixture, "Variable-length blob round trip") {
    create_data_table();
    if (!options.supports_blob) {
        MESSAGE("Blob tests skipped for this engine");
        return;
    }

    db->begin();
    stmt = db->prepare(db->engine() == "mssql"
        ? "INSERT INTO test(i,bl) VALUES(?,CAST(? AS VARBINARY(MAX)))"
        : "INSERT INTO test(i,bl) VALUES(?,?)");
    for (std::size_t i = 0; i < data_sizes.size(); ++i) {
        const int size = data_sizes[i];
        std::stringstream value(make_data(size, static_cast<unsigned>(i)));
        stmt->bind(1, size);
        stmt->bind(2, value);
        stmt->exec();
        stmt->reset();
    }
    db->commit();

    stmt = db->prepare("SELECT bl FROM test WHERE i=?");
    for (std::size_t i = 0; i < data_sizes.size(); ++i) {
        const int size = data_sizes[i];
        if (options.pq_oid) db->begin();
        stmt->bind(1, size);
        result = stmt->query();
        REQUIRE(result->next());
        std::ostringstream actual;
        REQUIRE(result->fetch(0, actual));
        CHECK(actual.str() == make_data(size, static_cast<unsigned>(i)));
        result.reset();
        stmt->reset();
        if (options.pq_oid) db->commit();
    }
}

TEST_CASE_FIXTURE(DatabaseFixture, "Integer range checks and floating-point conversions") {
    create_data_table();
    exec("INSERT INTO test(i) VALUES(32768)");
    stmt = db->prepare("SELECT i FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    short signed_short = 0;
    CHECK_THROWS_AS(result->fetch(0, signed_short), cppdb::bad_value_cast);
    unsigned short unsigned_short = 0;
    CHECK(result->fetch(0, unsigned_short));
    CHECK(unsigned_short == 32768);

    unsigned unsigned_int = 0;
    if (options.supports_64bit_integer) {
        clear_table();
        exec("INSERT INTO test(i) VALUES(2147483648)");
        stmt = db->prepare("SELECT i FROM test");
        result = stmt->query();
        REQUIRE(result->next());
        int signed_int = 0;
        CHECK_THROWS_AS(result->fetch(0, signed_int), cppdb::bad_value_cast);
        CHECK(result->fetch(0, unsigned_int));
        CHECK(unsigned_int == 2147483648U);
        long long signed_long_long = 0;
        CHECK(result->fetch(0, signed_long_long));
        CHECK(signed_long_long == 2147483648LL);
    }

    clear_table();
    exec("INSERT INTO test(i) VALUES(-1)");
    stmt = db->prepare("SELECT i FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    unsigned_short = 0;
    unsigned_int = 0;
    unsigned long unsigned_long = 0;
    unsigned long long unsigned_long_long = 0;
    short signed_short_value = 0;
    int signed_int_value = 0;
    long signed_long_value = 0;
    long long signed_long_long_value = 0;
    CHECK_THROWS_AS(result->fetch(0, unsigned_short), cppdb::bad_value_cast);
    CHECK_THROWS_AS(result->fetch(0, unsigned_int), cppdb::bad_value_cast);
    CHECK_THROWS_AS(result->fetch(0, unsigned_long), cppdb::bad_value_cast);
    CHECK_THROWS_AS(result->fetch(0, unsigned_long_long), cppdb::bad_value_cast);
    REQUIRE(result->fetch(0, signed_short_value));
    CHECK(signed_short_value == -1);
    REQUIRE(result->fetch(0, signed_int_value));
    CHECK(signed_int_value == -1);
    REQUIRE(result->fetch(0, signed_long_value));
    CHECK(signed_long_value == -1);
    REQUIRE(result->fetch(0, signed_long_long_value));
    CHECK(signed_long_long_value == -1);

    clear_table();
    exec("INSERT INTO test(r) VALUES(33000.11)");
    stmt = db->prepare("SELECT r FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    int converted = 0;
    short narrow = 0;
    CHECK(result->fetch(0, converted));
    CHECK((converted == 33000 || converted == 33001));
    CHECK_THROWS_AS(result->fetch(0, narrow), cppdb::bad_value_cast);

    clear_table();
    exec("INSERT INTO test(r) VALUES(-1e12)");
    stmt = db->prepare("SELECT r FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    long long negative = 0;
    unsigned long long positive = 0;
    CHECK_THROWS_AS(result->fetch(0, converted), cppdb::bad_value_cast);
    CHECK(result->fetch(0, negative));
    CHECK(negative == -1000000000000LL);
    CHECK_THROWS_AS(result->fetch(0, positive), cppdb::bad_value_cast);
}

TEST_CASE_FIXTURE(DatabaseFixture, "Fetch conversions: string to integer and datetime") {
    create_data_table();
    exec("INSERT INTO test(s) VALUES('10')");
    stmt = db->prepare("SELECT s FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    int integer = 0;
    CHECK(result->fetch(0, integer));
    CHECK(integer == 10);

    clear_table();
    exec("INSERT INTO test(s) VALUES('2008-02-03 11:22:33')");
    stmt = db->prepare("SELECT s FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    std::tm value = {};
    CHECK(result->fetch(0, value));
    CHECK(value.tm_year == 2008 - 1900);
    CHECK(value.tm_mon == 1);
    CHECK(value.tm_mday == 3);
    CHECK(value.tm_hour == 11);
    CHECK(value.tm_min == 22);
    CHECK(value.tm_sec == 33);

    clear_table();
    exec("INSERT INTO test(i) VALUES(10)");
    stmt = db->prepare("SELECT i FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    CHECK(result->fetch(0, integer));
    CHECK(integer == 10);
}

TEST_CASE_FIXTURE(DatabaseFixture, "Bind conversions: integer and datetime to string, string to datetime") {
    create_data_table();
    stmt = db->prepare("INSERT INTO test(s) VALUES(?)");
    stmt->bind(1, 10);
    stmt->exec();
    stmt = db->prepare("SELECT s FROM test");
    result = stmt->query();
    REQUIRE(result->next());
    std::string text;
    CHECK(result->fetch(0, text));
    CHECK(text == "10");

    if (db->engine() != "mssql") {
        clear_table();
        const std::tm expected = make_time(2008, 2, 3, 11, 22, 33);
        stmt = db->prepare("INSERT INTO test(s) VALUES(?)");
        stmt->bind(1, expected);
        stmt->exec();
        stmt = db->prepare("SELECT s FROM test");
        result = stmt->query();
        REQUIRE(result->next());
        CHECK(result->fetch(0, text));
        CHECK(text == "2008-02-03 11:22:33");

        clear_table();
        stmt = db->prepare("INSERT INTO test(t) VALUES(?)");
        stmt->bind(1, "2008-02-03 11:22:33");
        stmt->exec();
        stmt = db->prepare("SELECT t FROM test");
        result = stmt->query();
        REQUIRE(result->next());
        std::tm actual = {};
        CHECK(result->fetch(0, actual));
        CHECK(actual.tm_year == 2008 - 1900);
        CHECK(actual.tm_mon == 1);
        CHECK(actual.tm_mday == 3);
        CHECK(actual.tm_hour == 11);
        CHECK(actual.tm_min == 22);
        CHECK(actual.tm_sec == 33);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: test_backend <connection_string> [doctest options]\n";
        return 1;
    }

    connection_string = argv[1];
	std::cout << connection_string << '\n';
    try {
        auto connection = std::shared_ptr<cppdb::backend::connection>(
            cppdb::driver_manager::instance().connect(connection_string));
        options.wide_api = connection->driver() == "odbc" &&
                           connection_string.find("utf=wide") != std::string::npos;
        if (connection->engine() != "mssql" && connection->engine() != "mysql" &&
            connection->engine() != "postgresql" && connection->engine() != "sqlite3") {
            options.supports_blob = false;
            options.supports_64bit_integer = false;
        }
        if (connection->engine() == "postgresql") {
            options.pq_oid = connection->driver() == "odbc" ||
                (connection->driver() == "postgresql" &&
                 connection_string.find("@blob=bytea") == std::string::npos);
        }
    } catch (const std::exception& error) {
        std::cerr << "Database connection failed: " << error.what() << '\n';
        return 1;
    }

    doctest::Context context;
    context.applyCommandLine(argc - 1, argv + 1);
    return context.run();
}