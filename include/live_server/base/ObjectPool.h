#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace live_server::base {

// 线程安全轻量对象池。
// acquire 返回带自定义 deleter 的 unique_ptr，离开作用域时自动归还对象，避免忘记 release。
template <typename T>
class ObjectPool {
public:
    struct State {
        explicit State(size_t maxCachedSizeValue) : maxCachedSize(maxCachedSizeValue) {}

        size_t maxCachedSize{0};
        bool closed{false};
        mutable std::mutex mutex;
        std::vector<T*> freeObjects;
    };

    class Deleter {
    public:
        Deleter() = default;
        explicit Deleter(std::shared_ptr<State> state) : state_(std::move(state)) {}

        void operator()(T* obj) const {
            if (obj == nullptr) {
                return;
            }

            auto state = state_;
            if (!state) {
                delete obj;
                return;
            }

            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->closed || state->freeObjects.size() >= state->maxCachedSize) {
                delete obj;
                return;
            }
            state->freeObjects.push_back(obj);
        }

    private:
        std::shared_ptr<State> state_;
    };

    using Ptr = std::unique_ptr<T, Deleter>;

    explicit ObjectPool(size_t initialSize = 0, size_t maxCachedSize = 1024)
        : state_(std::make_shared<State>(maxCachedSize)) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        for (size_t i = 0; i < initialSize && state_->freeObjects.size() < state_->maxCachedSize; ++i) {
            state_->freeObjects.push_back(new T());
        }
    }

    ~ObjectPool() {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->closed = true;
        for (T* obj : state_->freeObjects) {
            delete obj;
        }
        state_->freeObjects.clear();
    }

    ObjectPool(const ObjectPool&) = delete;
    ObjectPool& operator=(const ObjectPool&) = delete;

    template <typename... Args>
    Ptr acquire(Args&&... args) {
        T* obj = nullptr;
        {
            std::lock_guard<std::mutex> lock(state_->mutex);
            if (!state_->freeObjects.empty()) {
                obj = state_->freeObjects.back();
                state_->freeObjects.pop_back();
            }
        }

        if (obj == nullptr) {
            obj = new T();
        }

        resetObject(obj, std::forward<Args>(args)...);
        return Ptr(obj, Deleter(state_));
    }

    size_t cachedSize() const {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->freeObjects.size();
    }

private:
    template <typename... Args>
    static void resetObject(T* obj, Args&&... args) {
        resetObjectImpl(obj, 0, std::forward<Args>(args)...);
    }

    template <typename U, typename... Args>
    static auto resetObjectImpl(U* obj, int, Args&&... args)
        -> decltype(obj->reset(std::forward<Args>(args)...), void()) {
        // 优先调用 T::reset(args...)，让对象自己清理内部状态。
        obj->reset(std::forward<Args>(args)...);
    }

    template <typename U, typename... Args>
    static void resetObjectImpl(U* obj, long, Args&&... args) {
        // 没有 reset 方法时，用赋值方式恢复为新构造状态。
        *obj = U(std::forward<Args>(args)...);
    }

    std::shared_ptr<State> state_;
};

} // namespace live_server::base
