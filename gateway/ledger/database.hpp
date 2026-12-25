#pragma once
// Thin RAII layer over libpq: parameters are always bound, errors carry their SQLSTATE.
#include <libpq-fe.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ceg {

class DatabaseError : public std::runtime_error {
 public:
  DatabaseError(const std::string& message, std::string sqlstate)
      : std::runtime_error(message), sqlstate_(std::move(sqlstate)) {}
  // serialization_failure or deadlock_detected: the transaction may simply be run again.
  [[nodiscard]] bool retryable() const noexcept { return sqlstate_ == "40001" || sqlstate_ == "40P01"; }

 private:
  std::string sqlstate_;
};

class Result {
 public:
  explicit Result(PGresult* result) : result_(result, PQclear) {}
  [[nodiscard]] int rows() const noexcept { return PQntuples(result_.get()); }
  [[nodiscard]] std::string_view get(int row, int column) const noexcept {
    return {PQgetvalue(result_.get(), row, column),
            static_cast<std::size_t>(PQgetlength(result_.get(), row, column))};
  }
  [[nodiscard]] std::int64_t number(int row, int column) const { return std::stoll(std::string(get(row, column))); }

 private:
  std::unique_ptr<PGresult, decltype(&PQclear)> result_;
};

class Database {
 public:
  explicit Database(std::string url) : url_(std::move(url)), connection_(nullptr, PQfinish) { connect(); }

  void connect() {
    connection_.reset(PQconnectdb(url_.c_str()));
    if (!connected()) throw DatabaseError(PQerrorMessage(connection_.get()), "08006");
  }
  [[nodiscard]] bool connected() const noexcept { return PQstatus(connection_.get()) == CONNECTION_OK; }

  Result query(const char* sql, const std::vector<std::string>& params = {}) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& p : params) values.push_back(p.c_str());
    PGresult* raw = PQexecParams(connection_.get(), sql, static_cast<int>(values.size()), nullptr,
                                 values.data(), nullptr, nullptr, 0);
    Result result(raw);
    const auto status = PQresultStatus(raw);
    if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
      const char* state = PQresultErrorField(raw, PG_DIAG_SQLSTATE);
      throw DatabaseError(PQerrorMessage(connection_.get()), state != nullptr ? state : "08006");
    }
    return result;
  }

  void rollback() noexcept {
    if (PQtransactionStatus(connection_.get()) != PQTRANS_IDLE) PQclear(PQexec(connection_.get(), "ROLLBACK"));
  }

 private:
  std::string url_;
  std::unique_ptr<PGconn, decltype(&PQfinish)> connection_;
};

}  // namespace ceg
