#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

template <typename T>
struct Handle {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;
    explicit operator bool() const { return index != UINT32_MAX && generation != 0; }
    bool operator==(const Handle&) const = default;
};

class ResourceManager {
public:
    ResourceManager() = default;
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    template <typename T>
    using Loader = std::function<std::unique_ptr<T>(const typename T::Description&)>;

    template <typename T>
    bool registerLoader(Loader<T> loader) {
        if (!loader) return false;
        auto* storage = pool<T>();
        if (storage) {
            if (!storage->keys.empty()) return false;
            storage->loader = std::move(loader);
        } else {
            pools_.emplace(std::type_index(typeid(T)), std::make_unique<Pool<T>>(std::move(loader)));
        }
        return true;
    }

    template <typename T>
    void unregisterLoader() {
        if (auto* storage = pool<T>()) {
            storage->clear();
            storage->loader = {};
        }
    }

    template <typename T>
    Handle<T> load(std::string_view key, const typename T::Description& description) {
        auto* storage = pool<T>();
        if (!storage || !storage->loader || key.empty()) return {};
        const std::string name(key);
        if (const auto found = storage->keys.find(name); found != storage->keys.end()) {
            const auto& slot = storage->slots[found->second];
            if (slot.description != description) return {};
            return {found->second, slot.generation};
        }
        auto resource = storage->loader(description);
        if (!resource) return {};
        const bool reuse = storage->freeHead != UINT32_MAX;
        if (!reuse && storage->slots.size() >= UINT32_MAX) return {};
        const uint32_t index = reuse ? storage->freeHead : static_cast<uint32_t>(storage->slots.size());
        if (!reuse) storage->slots.emplace_back();
        auto& slot = storage->slots[index];
        slot.description = description;
        slot.key = name;
        storage->keys.emplace(name, index);
        if (reuse) storage->freeHead = slot.nextFree;
        slot.resource = std::move(resource);
        return {index, slot.generation};
    }

    template <typename T>
    bool unload(Handle<T> handle) {
        if (!get(handle)) return false;
        pool<T>()->release(handle.index);
        return true;
    }

    template <typename T>
    const T* get(Handle<T> handle) const {
        const auto* storage = pool<T>();
        if (!storage || handle.index >= storage->slots.size()) return nullptr;
        const auto& slot = storage->slots[handle.index];
        return slot.generation == handle.generation ? slot.resource.get() : nullptr;
    }

    bool reloadAll() {
        try {
            for (auto& [type, storage] : pools_) {
                if (!storage->prepareReload()) {
                    for (auto& [type, storage] : pools_) storage->cancelReload();
                    return false;
                }
            }
        } catch (...) {
            for (auto& [type, storage] : pools_) storage->cancelReload();
            throw;
        }
        for (auto& [type, storage] : pools_) storage->commitReload();
        for (auto& [type, storage] : pools_) storage->cancelReload();
        return true;
    }

private:
    struct Storage {
        virtual ~Storage() = default;
        virtual void clear() = 0;
        virtual bool prepareReload() = 0;
        virtual void commitReload() noexcept = 0;
        virtual void cancelReload() noexcept = 0;
    };

    template <typename T>
    struct Pool : Storage {
        struct Slot {
            std::unique_ptr<T> resource;
            typename T::Description description{};
            std::string key;
            uint32_t generation = 1;
            uint32_t nextFree = UINT32_MAX;
        };

        explicit Pool(Loader<T> loader) : loader(std::move(loader)) {}

        void release(uint32_t index) {
            auto& slot = slots[index];
            keys.erase(slot.key);
            slot.resource.reset();
            slot.key.clear();
            if (slot.generation != UINT32_MAX) {
                ++slot.generation;
                slot.nextFree = freeHead;
                freeHead = index;
            }
        }

        void clear() override {
            for (uint32_t index = 0; index < slots.size(); ++index) {
                if (slots[index].resource) release(index);
            }
        }

        bool prepareReload() override {
            if (keys.empty()) return true;
            replacements.resize(slots.size());
            for (size_t index = 0; index < slots.size(); ++index) {
                if (!slots[index].resource) continue;
                replacements[index] = loader(slots[index].description);
                if (!replacements[index]) return false;
            }
            return true;
        }

        void commitReload() noexcept override {
            for (size_t index = 0; index < replacements.size(); ++index) {
                if (replacements[index]) slots[index].resource.swap(replacements[index]);
            }
        }

        void cancelReload() noexcept override { replacements.clear(); }

        Loader<T> loader;
        std::vector<Slot> slots;
        std::vector<std::unique_ptr<T>> replacements;
        std::unordered_map<std::string, uint32_t> keys;
        uint32_t freeHead = UINT32_MAX;
    };

    template <typename T>
    Pool<T>* pool() {
        const auto found = pools_.find(std::type_index(typeid(T)));
        return found == pools_.end() ? nullptr : static_cast<Pool<T>*>(found->second.get());
    }

    template <typename T>
    const Pool<T>* pool() const {
        const auto found = pools_.find(std::type_index(typeid(T)));
        return found == pools_.end() ? nullptr : static_cast<const Pool<T>*>(found->second.get());
    }

    std::unordered_map<std::type_index, std::unique_ptr<Storage>> pools_;
};
