#include <sonde/expected.h>
#include <sonde/privateptr.h>
#include <sonde/version.h>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <type_traits>

using namespace Sonde;

// --- version -------------------------------------------------------------

TEST(Version, MacrosAgreeWithTheLibrary)
{
    EXPECT_STREQ(version(), SONDE_VERSION_STR);
    EXPECT_EQ(SONDE_VERSION,
              SONDE_VERSION_CHECK(SONDE_VERSION_MAJOR, SONDE_VERSION_MINOR, SONDE_VERSION_PATCH));
    EXPECT_GT(SONDE_VERSION_CHECK(1, 0, 0), SONDE_VERSION_CHECK(0, 255, 255));
    EXPECT_EQ(SONDE_VERSION_CHECK(0, 9, 0), 0x000900);
}

TEST(Version, DeprecatedSinceKeepsEverythingByDefault)
{
    EXPECT_TRUE(SONDE_DEPRECATED_SINCE(0, 9));
    EXPECT_TRUE(SONDE_DEPRECATED_SINCE(1, 0));
}

// --- Expected<T> ---------------------------------------------------------

TEST(Expected, HoldsAValue)
{
    const Expected<int> e = 42;
    EXPECT_TRUE(e.has_value());
    EXPECT_TRUE(static_cast<bool>(e));
    EXPECT_EQ(e.value(), 42);
    EXPECT_EQ(*e, 42);
    EXPECT_EQ(e.value_or(7), 42);
}

TEST(Expected, HoldsAnError)
{
    const Expected<int> e = failure(QStringLiteral("no such window"));
    EXPECT_FALSE(e.has_value());
    EXPECT_FALSE(static_cast<bool>(e));
    EXPECT_EQ(e.error().message, QStringLiteral("no such window"));
    EXPECT_EQ(e.error().kind, ErrorKind::Failed);
    EXPECT_EQ(e.value_or(7), 7);
}

TEST(Expected, NotHandledIsDistinguished)
{
    const Expected<QString> e = notHandled();
    ASSERT_FALSE(e);
    EXPECT_EQ(e.error().kind, ErrorKind::NotHandled);
    EXPECT_TRUE(e.error().message.isEmpty());
}

TEST(Expected, ValueAndErrorMayHaveTheSameType)
{
    const Expected<QString, QString> value = QStringLiteral("v");
    const Expected<QString, QString> error = Unexpected(QStringLiteral("e"));
    ASSERT_TRUE(value);
    EXPECT_EQ(*value, QStringLiteral("v"));
    ASSERT_FALSE(error);
    EXPECT_EQ(error.error(), QStringLiteral("e"));
}

TEST(Expected, ArrowReachesTheValue)
{
    struct Rect
    {
        int width = 0;
    };
    Expected<Rect> e = Rect{ 3 };
    EXPECT_EQ(e->width, 3);
    e->width = 4;
    EXPECT_EQ(e.value().width, 4);
}

TEST(Expected, MoveOnlyValues)
{
    Expected<std::unique_ptr<int>> e = std::make_unique<int>(5);
    const std::unique_ptr<int> p = std::move(e).value();
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(*p, 5);
}

TEST(Expected, PointerValuesConvert)
{
    struct Base
    {
    };
    struct Derived : Base
    {
    };
    Derived d;
    const Expected<Base *> e = &d;
    EXPECT_EQ(*e, &d);
    const Expected<Base *> null = nullptr;
    ASSERT_TRUE(null);
    EXPECT_EQ(*null, nullptr);
}

TEST(Expected, StructuredBindings)
{
    struct Where
    {
        int window = 0;
        double x = 0;
    };
    const Expected<Where> e = Where{ 2, 1.5 };
    ASSERT_TRUE(e);
    const auto [window, x] = *e;
    EXPECT_EQ(window, 2);
    EXPECT_EQ(x, 1.5);
}

TEST(ExpectedDeathTest, ValueOfAnErrorStopsLoudly)
{
    const Expected<int> e = failure(QStringLiteral("the window is hidden"));
    EXPECT_DEATH((void)e.value(), "the window is hidden");
}

TEST(Expected, ComparesWithExpectedsUnexpectedsAndValues)
{
    const Expected<int> one = 1;
    const Expected<int> alsoOne = 1;
    const Expected<int> two = 2;
    const Expected<int> broken = failure(QStringLiteral("broken"));
    const Expected<int> alsoBroken = failure(QStringLiteral("broken"));
    const Expected<int> other = failure(QStringLiteral("other"));
    EXPECT_TRUE(one == alsoOne);
    EXPECT_TRUE(one != two);
    EXPECT_TRUE(broken == alsoBroken);
    EXPECT_TRUE(broken != other);
    EXPECT_TRUE(one != broken);
    EXPECT_TRUE(broken == failure(QStringLiteral("broken")));
    EXPECT_TRUE(failure(QStringLiteral("other")) != broken);
    EXPECT_TRUE(one == 1);
    EXPECT_TRUE(2 == two);
    EXPECT_TRUE(broken != 1);
    EXPECT_EQ(one, alsoOne); // what a test of a function returning Expected writes
    EXPECT_TRUE(Expected<int>(notHandled()) != broken); // the kinds differ
}

// --- Expected<void> ------------------------------------------------------

TEST(ExpectedVoid, SucceedsByDefault)
{
    const Expected<void> e;
    EXPECT_TRUE(e.has_value());
    EXPECT_TRUE(static_cast<bool>(e));
    e.value();
    *e;
}

TEST(ExpectedVoid, Compares)
{
    const Expected<void> ok;
    const Expected<void> alsoOk;
    const Expected<void> refused = failure(QStringLiteral("refused"));
    EXPECT_TRUE(ok == alsoOk);
    EXPECT_TRUE(ok != refused);
    EXPECT_TRUE(refused == failure(QStringLiteral("refused")));
    EXPECT_TRUE(refused != Expected<void>(failure(QStringLiteral("other"))));
}

TEST(ExpectedVoid, HoldsAnError)
{
    const Expected<void> e = failure(QStringLiteral("refused"));
    ASSERT_FALSE(e);
    EXPECT_EQ(e.error().message, QStringLiteral("refused"));
}

TEST(ExpectedVoidDeathTest, ValueOfAnErrorStopsLoudly)
{
    const Expected<void> e = failure(QStringLiteral("refused"));
    EXPECT_DEATH(e.value(), "refused");
}

TEST(ExpectedVoidDeathTest, ErrorOfASuccessStopsLoudly)
{
    const Expected<void> e;
    EXPECT_DEATH((void)e.error(), "called on success");
}

// --- PrivatePtr ----------------------------------------------------------

static_assert(std::is_same_v<decltype(std::declval<PrivatePtr<int> &>().get()), int *>);
static_assert(std::is_same_v<decltype(std::declval<const PrivatePtr<int> &>().get()), const int *>);
static_assert(std::is_same_v<decltype(std::declval<const PrivatePtr<int> &>().operator->()),
                             const int *>);
static_assert(std::is_same_v<decltype(*std::declval<const PrivatePtr<int> &>()), const int &>);
static_assert(!std::is_copy_constructible_v<PrivatePtr<int>>);
static_assert(std::is_nothrow_move_constructible_v<PrivatePtr<int>>);

TEST(PrivatePtr, OwnsAndPropagatesConst)
{
    PrivatePtr<std::string> p(new std::string("abc"));
    ASSERT_TRUE(p);
    p->append("d");
    const PrivatePtr<std::string> &c = p;
    EXPECT_EQ(*c, "abcd");
    PrivatePtr<std::string> moved = std::move(p);
    EXPECT_EQ(moved->size(), 4U);
    moved.reset();
    EXPECT_FALSE(moved);
}
