#include "live_server/base/ObjectPool.h"

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using live_server::base::ObjectPool;

namespace {

struct PooledObject {
    int value{0};
    std::string text;

    void reset(int newValue, std::string newText = "") {
        value = newValue;
        text = std::move(newText);
    }
};

struct CountedObject {
    static std::atomic<int> destructCount;

    int value{0};

    ~CountedObject() {
        ++destructCount;
    }

    void reset(int newValue = 0) {
        value = newValue;
    }
};

std::atomic<int> CountedObject::destructCount{0};

} // namespace

TEST(ObjectPoolTest, AcquireReturnsObject) {
    ObjectPool<PooledObject> pool(1, 8);
    auto obj = pool.acquire(10, "hello");

    ASSERT_NE(obj.get(), nullptr);
    EXPECT_EQ(obj->value, 10);
    EXPECT_EQ(obj->text, "hello");
}

TEST(ObjectPoolTest, ReleasedObjectCanBeReused) {
    ObjectPool<PooledObject> pool(0, 8);
    PooledObject* raw = nullptr;

    {
        auto obj = pool.acquire(1, "first");
        raw = obj.get();
    }

    auto reused = pool.acquire(2, "second");
    EXPECT_EQ(reused.get(), raw);
    EXPECT_EQ(reused->value, 2);
    EXPECT_EQ(reused->text, "second");
}

TEST(ObjectPoolTest, ResetClearsOldState) {
    ObjectPool<PooledObject> pool(0, 8);

    {
        auto obj = pool.acquire(1, "old");
        EXPECT_EQ(obj->text, "old");
    }

    auto obj = pool.acquire(2, "new");
    EXPECT_EQ(obj->value, 2);
    EXPECT_EQ(obj->text, "new");
}

TEST(ObjectPoolTest, MaxCachedSizeLimitsFreeList) {
    ObjectPool<PooledObject> pool(0, 2);
    std::vector<ObjectPool<PooledObject>::Ptr> objects;

    for (int i = 0; i < 5; ++i) {
        objects.push_back(pool.acquire(i));
    }
    objects.clear();

    EXPECT_EQ(pool.cachedSize(), 2U);
}

TEST(ObjectPoolTest, ConcurrentAcquireReleaseDoesNotCrash) {
    ObjectPool<PooledObject> pool(8, 64);
    std::vector<std::thread> threads;

    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&pool, i] {
            for (int j = 0; j < 1000; ++j) {
                auto obj = pool.acquire(i * 1000 + j, "x");
                ASSERT_NE(obj.get(), nullptr);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_LE(pool.cachedSize(), 64U);
}

TEST(ObjectPoolTest, DestructorReleasesCachedObjects) {
    CountedObject::destructCount = 0;

    {
        ObjectPool<CountedObject> pool(0, 4);
        auto a = pool.acquire(1);
        auto b = pool.acquire(2);
    }

    EXPECT_EQ(CountedObject::destructCount.load(), 2);
}

TEST(ObjectPoolTest, ObjectCanOutlivePoolSafely) {
    CountedObject::destructCount = 0;
    ObjectPool<CountedObject>::Ptr obj;

    {
        ObjectPool<CountedObject> pool(0, 4);
        obj = pool.acquire(7);
        EXPECT_EQ(obj->value, 7);
    }

    // 对象池已析构，deleter 仍持有共享状态；此时释放对象应直接 delete，不访问悬空池指针。
    EXPECT_EQ(CountedObject::destructCount.load(), 0);
    obj.reset();
    EXPECT_EQ(CountedObject::destructCount.load(), 1);
}
