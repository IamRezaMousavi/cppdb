#!/usr/bin/bash

set -uo pipefail

TEST_DIR="./build/test"
REPORT_FILE="$TEST_DIR/report.txt"
ALL_FILE="$TEST_DIR/all.txt"
FAIL_FILE="$TEST_DIR/fail.txt"

FAILED=0
TOTAL=0

touch "$ALL_FILE"
touch "$FAIL_FILE"
touch "$REPORT_FILE"

run_test() {
    local name="$1"
    shift

    TOTAL=$((TOTAL + 1))

    echo
    echo "========================================"
    echo "Running: $name"
    echo "========================================"

    if "$@" 2>&1 | tee "$REPORT_FILE"; then
        echo "[PASS] $name"
    else
        local status=$?
        FAILED=$((FAILED + 1))

        echo "[FAIL] $name (exit code: $status)"

        {
            echo "========================================"
            echo "FAILED: $name (exit code: $status)"
            echo "========================================"
            cat "$REPORT_FILE"
            echo
        } >> "$FAIL_FILE"
    fi

    {
        echo "========================================"
        echo "$name"
        echo "========================================"
        cat "$REPORT_FILE"
        echo
    } >> "$ALL_FILE"
}

CONNECTION_STRINGS=(
    'sqlite3:db=/tmp/test.db'
    'mysql:database=test1;user=test1;password=test1;host=127.0.0.1;port=3306'
    'postgresql:dbname=test1;user=test1;password=test1;host=127.0.0.1;port=5432;@blob=bytea'
    # 'postgresql:dbname=test1;user=test1;password=test1' \
    # 'odbc:Driver=MySQL;UID=test1;PWD=test1;Database=test1;@engine=mysql' \
    # 'odbc:Driver=Sqlite3;Database=/tmp/test.db;@engine=sqlite3' \
    # 'odbc:Driver=PostgreSQL ANSI;Database=test;@engine=postgresql'

    # This is not supported by FreeTDS driver:
    # 'odbc:DSN=MSSQL;UID=root;PWD=rootroot;@engine=mssql'
    # 'odbc:DSN=MSSQL;UID=root;PWD=rootroot;@engine=mssql;@utf=wide'
)

SUFFIXES=(
    ''
    ';@use_prepared=off'
    ';@pool_size=5'
    ';@use_prepared=off;@pool_size=5'
)

for STR in "${CONNECTION_STRINGS[@]}"; do
    for SUFFIX in "${SUFFIXES[@]}"; do
        run_test "test_backend ($STR$SUFFIX)" \
            "$TEST_DIR/test_backend" "$STR$SUFFIX"

        run_test "test_basic ($STR$SUFFIX)" \
            "$TEST_DIR/test_basic" "$STR$SUFFIX"
    done
done

run_test "test_caching" "$TEST_DIR/test_caching"

# run_test "test_perf (MySQL)" \
#     "$TEST_DIR/test_perf" \
#     'mysql:user=test1;password=test1;database=test1;host=127.0.0.1;port=3306;opt_reconnect=1;opt_read_timeout=10;opt_compress=1;@pool_size=15'

echo
echo "========================================"
echo "Test Summary"
echo "========================================"
echo "Total:  $TOTAL"
echo "Passed: $((TOTAL - FAILED))"
echo "Failed: $FAILED"
echo "========================================"

if (( FAILED > 0 )); then
    echo "Some tests failed. See $FAIL_FILE"
    exit 1
fi

echo "All tests passed successfully!"
exit 0
