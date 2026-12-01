/// @file chorestore_test.cpp
/// @brief Tests for ChoreStore. Prints each failure and exits with 1 if there was any.

#include "chorestore.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTemporaryDir>

#include <iostream>

namespace {

/// @brief Counts the checks that fail, and prints each.
class Checks
{
public:
    /// @brief Counts and prints a failed check.
    void operator()(bool ok, const char *what)
    {
        if (!ok) {
            std::cerr << "FAIL: " << what << '\n';
            ++m_failures;
        }
    }
    /// @brief Checks that failed so far.
    int failures() const { return m_failures; }

private:
    int m_failures = 0; ///< Checks that failed so far.
};

/// @brief Adding gives each chore its own id, and removing takes the right one.
void addAndRemove(Checks &check)
{
    ChoreStore store({ });
    const int milk = store.add(QStringLiteral("Buy milk"));
    const int rent = store.add(QStringLiteral("Pay rent"));
    check(milk != rent, "two chores get different ids");
    check(store.rowCount() == 2, "two chores added");
    check(store.openCount() == 2, "new chores are open");
    check(store.remove(milk), "remove finds the chore");
    check(store.rowCount() == 1 && store.idAt(0) == rent, "remove takes only that chore");
    check(!store.remove(milk), "removing it again fails");
}

/// @brief What is saved is loaded back, done or not.
void saveAndLoad(Checks &check)
{
    const QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("chores.json"));
    {
        ChoreStore store(path);
        store.add(QStringLiteral("Water plants"));
        store.add(QStringLiteral("Fix bike"));
        store.item(1)->setCheckState(Qt::Checked);
        check(store.save(), "save succeeds");
    }
    ChoreStore loaded(path);
    check(loaded.load(), "load succeeds");
    check(loaded.rowCount() == 2, "both chores are loaded");
    check(loaded.item(0)->text() == QStringLiteral("Water plants"), "titles are kept");
    check(loaded.openCount() == 1, "done is kept");
}

/// @brief A missing file is an empty list.
void missingFile(Checks &check)
{
    const QTemporaryDir dir;
    ChoreStore store(dir.filePath(QStringLiteral("none.json")));
    check(store.load(), "a missing file loads");
    check(store.rowCount() == 0, "as an empty list");
}

} // namespace

/// @brief Runs the tests.
int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    Checks check;
    addAndRemove(check);
    saveAndLoad(check);
    missingFile(check);
    std::cout << (check.failures() ? "chorestore tests failed" : "chorestore tests passed") << '\n';
    return check.failures() ? 1 : 0;
}
