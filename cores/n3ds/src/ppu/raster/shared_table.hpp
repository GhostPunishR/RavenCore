#pragma once

#include <memory>

// Tables que plusieurs relevés des réglages se partagent : elles ne sont recopiées que
// si le programme les récrit alors qu'un tracé en attente s'en sert encore.
namespace ravenemu::n3ds {

template <class Value>
class SharedTable {
public:
    [[nodiscard]] const Value& operator*() const noexcept { return *value_; }
    [[nodiscard]] const Value* operator->() const noexcept { return value_.get(); }
    template <class Archive>
    void serialize(Archive& archive) {
        if constexpr (Archive::loading) archive(edit());
        else archive(*value_);
    }
    // Les relevés naissent et disparaissent sur un seul fil : le compte est exact.
    [[nodiscard]] Value& edit() {
        if (value_.use_count() != 1) value_ = std::make_shared<Value>(*value_);
        return *value_;
    }

private:
    std::shared_ptr<Value> value_ = std::make_shared<Value>();
};

} // namespace ravenemu::n3ds
