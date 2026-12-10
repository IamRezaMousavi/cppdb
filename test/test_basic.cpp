#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cppdb/connection_specific.hpp>
#include <cppdb/drivers/mysql_backend.hpp>
#include <cppdb/drivers/odbc_backend.hpp>
#include <cppdb/drivers/postgres_backend.hpp>
#include <cppdb/drivers/sqlite3_backend.hpp>
#include <cppdb/frontend.hpp>

#include <ctime>
#include <memory>
#include <string>

class my_specific_a : public cppdb::connection_specific_data {
public:
    int val;

    explicit my_specific_a(int v = 0) : val(v) {}
};

class my_specific_b : public cppdb::connection_specific_data {
public:
    int val;

    explicit my_specific_b(int v = 0) : val(v) {}
};

static int call_counter = 0;

static void caller(cppdb::session &) {
    ++call_counter;
}

struct functor_caller {
    void operator()(cppdb::session &) const {
        ++call_counter;
    }
};

class database_fixture {
public:
    cppdb::session sql;
    std::string connection_string;

    explicit database_fixture(const std::string &cs)
        : sql(cs), connection_string(cs) {
        initialize();
    }

    void initialize() {
        try {
            sql << "DROP TABLE test" << cppdb::exec;
        } catch (const cppdb::cppdb_error &) {
        }

        if (sql.engine() == "sqlite3") {
            sql << "CREATE TABLE test ("
                   "id INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, "
                   "n INTEGER, f REAL, t TIMESTAMP, name TEXT)"
                << cppdb::exec;
        } else if (sql.engine() == "mysql") {
            sql << "CREATE TABLE test ("
                   "id INTEGER PRIMARY KEY AUTO_INCREMENT NOT NULL, "
                   "n INTEGER, f REAL, t TIMESTAMP, name TEXT)"
                << cppdb::exec;
        } else if (sql.engine() == "postgresql") {
            sql << "CREATE TABLE test ("
                   "id SERIAL PRIMARY KEY NOT NULL, "
                   "n INTEGER, f DOUBLE PRECISION, t TIMESTAMP, name TEXT)"
                << cppdb::exec;
        } else if (sql.engine() == "mssql") {
            sql << "CREATE TABLE test ("
                   "id INTEGER IDENTITY(1,1) PRIMARY KEY NOT NULL, "
                   "n INTEGER, f DOUBLE PRECISION, t DATETIME, name TEXT)"
                << cppdb::exec;
        } else {
            FAIL("Unknown database engine: " << sql.engine());
        }
    }

    void insert_rows(const std::tm &t) {
        {
            cppdb::statement stat =
                sql << "INSERT INTO test(n,f,t,name) VALUES(?,?,?,?)"
                    << 10
                    << 3.1415926565
                    << t
                    << "Hello 'World'";

            stat.exec();

            CHECK(stat.sequence_last("test_id_seq") == 1);
            CHECK(stat.affected() == 1);
        }

        {
            cppdb::statement stat =
                sql << "INSERT INTO test(n,f,t,name) VALUES(?,?,?,?)"
                    << cppdb::Optional<int>(10)
                    << cppdb::Optional<float>(cppdb::nullopt)
                    << cppdb::Optional<std::tm>(t)
                    << cppdb::Optional<std::string>("Hello 'World'")
                    << cppdb::exec;

            CHECK(stat.sequence_last("test_id_seq") == 2);
            CHECK(stat.affected() == 1);
        }
    }

    void select_rows(const std::string &expected_time) {
        cppdb::result res;

        if (sql.engine() == "mssql") {
            res = sql << "SELECT TOP 10 id,n,f,t,name FROM test";
        } else {
            res = sql << "SELECT id,n,f,t,name FROM test LIMIT 10";
        }

        int n = 0;

        while (res.next()) {
            cppdb::Optional<double> f = cppdb::nullopt;
            int id = -1;
            int k = -1;
            std::tm atime = std::tm();
            std::string name = "nonset";

            res >> id >> k >> f >> atime >> name;

            CHECK(id == n + 1);
            CHECK(k == 10);

            if (n == 0) {
                REQUIRE(f.has_value());
                CHECK(f.value() == doctest::Approx(3.1415926565));
            } else {
                CHECK_FALSE(f.has_value());
            }

            CHECK(asctime(&atime) == expected_time);
            CHECK(name == "Hello 'World'");

            ++n;
        }

        CHECK(n == 2);
    }
};

static std::string connection_string() {
    const char *env = std::getenv("CPPDB_CONNECTION_STRING");

    return env ? env : "sqlite3:db=db.db";
}

TEST_CASE("CppDB database CRUD") {
    database_fixture db(connection_string());

    std::time_t tt = std::time(NULL);
    std::tm t = *std::localtime(&tt);
    std::string torig = asctime(&t);

    SUBCASE("Insert rows") {
        db.insert_rows(t);
    }

    SUBCASE("Select rows") {
        db.insert_rows(t);
        db.select_rows(torig);
    }

    SUBCASE("Select a single row") {
        db.insert_rows(t);

        cppdb::result res =
            db.sql << "SELECT n FROM test WHERE id=?" << 1 << cppdb::row;

        REQUIRE_FALSE(res.empty());

        int val = 0;
        res >> val;

        CHECK(val == 10);

        res.clear();
    }

    SUBCASE("Delete rows") {
        db.insert_rows(t);

        cppdb::statement stat =
            db.sql << "DELETE FROM test WHERE 1<>0" << cppdb::exec;

        CHECK(stat.affected() == 2);
        CHECK_FALSE(stat.empty());

        stat.clear();

        CHECK(stat.empty());
        CHECK(cppdb::statement().empty());
    }
}

TEST_CASE("CppDB connection specific data") {
    cppdb::session sql(connection_string());

    sql.reset_specific(std::make_shared<my_specific_a>(10));

    CHECK(sql.get_specific<my_specific_b>() == nullptr);
    REQUIRE(sql.get_specific<my_specific_a>() != nullptr);
    CHECK(sql.get_specific<my_specific_a>()->val == 10);

    sql.reset_specific(std::make_shared<my_specific_b>(20));

    CHECK(sql.get_specific<my_specific_b>() != nullptr);
    CHECK(sql.get_specific<my_specific_a>() != nullptr);
    CHECK(sql.get_specific<my_specific_a>()->val == 10);
    CHECK(sql.get_specific<my_specific_b>()->val == 20);

    sql.reset_specific<my_specific_b>();

    CHECK(sql.get_specific<my_specific_b>() == nullptr);
    CHECK(sql.get_specific<my_specific_a>() != nullptr);

    std::shared_ptr<my_specific_a> p =
        sql.release_specific<my_specific_a>();

    REQUIRE(p != nullptr);

    p.reset();

    CHECK(sql.get_specific<my_specific_a>() == nullptr);
    CHECK(sql.release_specific<my_specific_a>() == nullptr);
}

TEST_CASE("CppDB once callback") {
    cppdb::session sql(connection_string());

    call_counter = 0;

    CHECK(call_counter == 0);
    CHECK_FALSE(sql.once_called());

    sql.once(&caller);

    CHECK(sql.once_called());
    CHECK(call_counter == 1);

    sql.once(&caller);

    CHECK(call_counter == 1);

    sql.close();

    const bool have_pool =
        connection_string().find("@pool_size") != std::string::npos;

    sql.open(connection_string());

    CHECK(sql.once_called() == have_pool);

    sql.once(functor_caller());

    CHECK(call_counter == (have_pool ? 1 : 2));
}
