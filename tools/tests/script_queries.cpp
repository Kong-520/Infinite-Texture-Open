#include "services/ScriptQueries.h"
#include <atomic>
#include <future>
#include <iostream>

using namespace infinite;
using namespace std::chrono_literals;

namespace {
int checks = 0;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

Json completed(ScriptQueries& queries, const std::string& owner, const std::string& document,
    const std::string& ticket) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    for (;;) {
        auto result = queries.take(owner, document, ticket);
        if (stringField(result.get(), "status") != "pending") return result;
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Query worker timeout");
        std::this_thread::sleep_for(1ms);
    }
}

void lifecycle() {
    std::atomic<int64_t> milliseconds{0};
    ScriptQueries queries([&] { return ScriptQueries::Time{} + std::chrono::milliseconds(milliseconds.load()); });
    std::promise<void> entered, release;
    auto wait = release.get_future();
    const auto ticket = queries.start("main", "doc1", [&] {
        entered.set_value();
        wait.wait();
        return parse("{\"ready\":true}");
    });
    entered.get_future().wait();
    check(ticket.size() == 36 && ticket[14] == '4', "Legacy UUID ticket");
    check(queries.start("main", "doc1", object).empty(), "One pending query per owner");
    check(queries.start("main", "doc2", object).empty(), "Pending request blocks replacement");
    check(stringField(queries.take("other", "doc1", ticket).get(), "status") == "unavailable", "Owner isolation");
    check(stringField(queries.take("main", "doc2", ticket).get(), "status") == "unavailable", "Document isolation");
    check(stringField(queries.take("main", "doc1", "wrong").get(), "status") == "unavailable", "Wrong ticket");
    check(stringField(queries.take("main", "doc1", ticket).get(), "status") == "pending", "Pending result");
    release.set_value();
    auto result = completed(queries, "main", "doc1", ticket);
    check(stringField(result.get(), "status") == "done", "Completed result");
    check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(result.get(), "data"), "ready")), "JSON data retained");
    check(stringField(queries.take("main", "doc1", ticket).get(), "status") == "unavailable", "Single consumption");
    const auto failed = queries.start("main", "doc1", []() -> Json { throw std::runtime_error("failure"); });
    result = completed(queries, "main", "doc1", failed);
    check(stringField(result.get(), "status") == "error" && stringField(result.get(), "error") == "query_failed", "Legacy error envelope");
    const auto unavailable = queries.start("main", "doc1", []() -> Json {
        throw Error("inventory_unavailable", "Inventory is unavailable");
    });
    result = completed(queries, "main", "doc1", unavailable);
    check(stringField(result.get(), "status") == "error" && stringField(result.get(), "error") == "inventory_unavailable",
        "Business error code reaches the script query result");

    // A barrier behind the first request observes its published result without consuming it.
    const auto expires = queries.start("main", "doc1", object);
    const auto barrier = queries.start("barrier", "doc1", object);
    completed(queries, "barrier", "doc1", barrier);
    check(queries.start("main", "doc1", object).empty(), "Unclaimed result blocks same document");
    milliseconds = 4999;
    check(queries.start("main", "doc1", object).empty(), "Result retained until five seconds");
    milliseconds = 5000;
    check(stringField(queries.take("main", "doc1", expires).get(), "status") == "unavailable", "Expiry is exclusive");
    const auto replacement = queries.start("main", "doc1", object);
    check(!replacement.empty(), "Expired result permits next query");
    completed(queries, "main", "doc1", replacement);
}

void cancellation() {
    ScriptQueries queries;
    std::promise<void> entered, release;
    auto wait = release.get_future();
    const auto old = queries.start("main", "old", [&] {
        entered.set_value();
        wait.wait();
        return parse("{\"old\":true}");
    });
    entered.get_future().wait();
    std::atomic<bool> staleRead{false};
    queries.start("child", "old", [&] { staleRead = true; return object(); });
    queries.close("child");
    queries.close("main");
    const auto next = queries.start("main", "new", [] { return parse("{\"new\":true}"); });
    release.set_value();
    auto result = completed(queries, "main", "new", next);
    check(!staleRead, "Closed queued work never executes");
    check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(result.get(), "data"), "new")), "In-flight old result cannot replace successor");
    check(stringField(queries.take("main", "old", old).get(), "status") == "unavailable", "Closed ticket unavailable");
    queries.close("main");
    queries.close("main");
}
}

int main() {
    try {
        lifecycle();
        cancellation();
        std::cout << "PASS " << checks << " script query lifecycle checks\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
