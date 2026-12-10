#include <cppdb/frontend.hpp>
#include <cppdb/drivers/mysql_backend.hpp>
#include <cppdb/drivers/odbc_backend.hpp>
#include <cppdb/drivers/postgres_backend.hpp>
#include <cppdb/drivers/sqlite3_backend.hpp>

#include <chrono>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace {

const int record_count = 10000;
const int query_count = record_count * 10;
const char* const table_name = "test";
const char* const test_value = "Hello World";

typedef std::chrono::steady_clock Clock;

void print_report(const cppdb::session& sql, const std::string& connection) {
    std::cout << "===== CppDB Performance Test =====\n"
              << "Connection: " << connection << '\n'
              << "Engine: " << sql.engine() << '\n'
              << "Records: " << record_count << '\n'
              << "Iterations: " << query_count << '\n'
              << "==================================\n";
}

void create_table(cppdb::session& sql) {
    try {
        sql << "DROP TABLE test" << cppdb::exec;
    } catch (const cppdb::cppdb_error&) {
        // Table does not exist.
    }

    const std::string query =
        sql.engine() == "mysql"
            ? "CREATE TABLE test (id INTEGER PRIMARY KEY, val VARCHAR(100)) ENGINE=InnoDB"
            : "CREATE TABLE test (id INTEGER PRIMARY KEY, val VARCHAR(100))";

    sql << query << cppdb::exec;
}

void insert_records(cppdb::session& sql) {
    cppdb::transaction transaction(sql);
    cppdb::statement stmt = sql.prepare(
        "INSERT INTO test (id, val) VALUES (?, ?)"
    );
    for (int i = 0; i < record_count; ++i) {
        stmt.bind(1, i);
        stmt.bind(2, test_value);
        stmt.exec();
        stmt.reset();
    }
    transaction.commit();
}

double benchmark_select(cppdb::session& sql) {
    std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<int> distribution(0, record_count - 1);

    cppdb::statement stmt = sql.prepare(
        "SELECT val FROM test WHERE id = ?"
    );

    const Clock::time_point start = Clock::now();
    for (int i = 0; i < query_count; ++i) {
        std::string value;

        stmt.bind(1, distribution(generator));
        stmt.row() >> value;

        if (value != test_value)
            throw std::runtime_error("Unexpected query result");

        stmt.reset();
    }
    const Clock::time_point stop = Clock::now();

    return std::chrono::duration_cast<std::chrono::duration<double> >(
        stop - start
    ).count();
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <connection_string>\n";
        return EXIT_FAILURE;
    }

    try {
        const std::string connection = argv[1];
        cppdb::session sql(connection);

        print_report(sql, connection);

        create_table(sql);
        std::cout << "[SETUP] Table created\n";

        insert_records(sql);
        std::cout << "[INSERT] Inserted " << record_count << " records\n";

        const double elapsed = benchmark_select(sql);

        std::cout << "[SELECT] Completed " << query_count << " queries\n"
                  << "[TIME] " << std::fixed << std::setprecision(6)
                  << elapsed << " seconds\n";

        std::cout << "===== RESULT: OK =====\n";

    } catch (const std::exception& e) {
        std::cerr << "[ERROR] " << e.what() << '\n';
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
